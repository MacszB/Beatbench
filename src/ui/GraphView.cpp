#include "ui/GraphView.h"

#include "graph/Compose.h"
#include "model/JsValue.h"
#include "model/Lookup.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

namespace bb::ui
{
namespace
{
juce::String u (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
juce::String sub (int n) // a small number, as in y₂
{
    juce::String out;
    for (const auto c : std::to_string (n))
        out << juce::String::charToString (static_cast<juce::juce_wchar> (0x2080 + (c - '0')));
    return out;
}
// how it looks better, meaning the same
juce::String neat (const juce::String& s)
{
    juce::String t;
    for (int i = 0; i < s.length(); ++i)
        if (s[i] == 'p' && s[i + 1] == 'i' && s[i + 2] != 'c') // (not the one in pick)
        {
            t << u ("π");
            ++i;
        }
        else
            t << juce::String::charToString (s[i]);
    return t.replace ("*", u (" · ")).replace (u ("  ·"), u (" ·")).replace (u ("·  "), u ("· ")).replace (">=", u ("≥")).replace ("<=", u ("≤"));
}
constexpr int listWidth = 392, topHeight = 46;
} // namespace

juce::Colour GraphView::colourOf (int i)
{
    static const juce::uint32 all[] { 0xffff7a85, 0xff5fd6bd, 0xfff0c66e, 0xff6fb1ff, 0xffb69cff, 0xffff9f5a, 0xff9fd36b, 0xfff58fd0, 0xff6fd9e8, 0xffd9b48f, 0xffc8d06a, 0xffa6b3c9 };
    return juce::Colour (all[static_cast<size_t> (i) % std::size (all)]);
}

// Makes the sound away from the window. Lines that didn't change are kept, so one edit costs one line.
struct GraphView::Maker
{
    struct Job
    {
        std::shared_ptr<const graph::Score> score;
        std::vector<int> lines;
        bool building = false;
        double sampleRate = 48000;
    };
    std::vector<std::shared_ptr<const std::vector<float>>> parts (const Job& j, int mark)
    {
        std::vector<std::shared_ptr<const std::vector<float>>> out;
        for (const int i : j.lines)
        {
            const auto key = j.score->signature (i) + "@" + juce::String (j.sampleRate);
            {
                const std::scoped_lock l (lock);
                if (const auto it = kept.find (key); it != kept.end())
                {
                    it->second.second = ++uses;
                    out.push_back (it->second.first);
                    continue;
                }
            }
            auto x = std::make_shared<std::vector<float>> (j.score->render (i, j.sampleRate, [this, mark] { return mark != 0 && newest != mark; }));
            if (x->empty())
                return {};
            const std::scoped_lock l (lock);
            kept[key] = { x, ++uses };
            if (kept.size() > 48)
                kept.erase (std::min_element (kept.begin(), kept.end(), [] (auto& a, auto& b) { return a.second.second < b.second.second; }));
            out.push_back (x);
        }
        return out;
    }
    std::mutex lock;
    std::map<juce::String, std::pair<std::shared_ptr<const std::vector<float>>, long>> kept;
    long uses = 0;
    std::atomic<int> newest { 0 }, waiting { 0 };
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("Graph").withNumberOfThreads (1) }; // (last: it ends first)
};

// ---------------------------------------------------------------------------------------------------------------- the curves
class GraphView::Curves final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Curves (GraphView& v) : owner (v) { setOpaque (true); }
    void redraw() { stale = true; repaint(); }
    void follow()
    {
        const bool on = owner.playing && owner.host.isPlaying && owner.host.isPlaying();
        const auto beat = on ? std::optional<double> (owner.beatNow()) : std::nullopt;
        const int shown = owner.shownLines();
        if (shown != shownBefore || beat.has_value() != beatBefore.has_value())
        {
            shownBefore = shown;
            beatBefore = beat;
            return redraw();
        }
        if (beat)
        {
            const int a = juce::roundToInt (xOf (*beatBefore)), b = juce::roundToInt (xOf (*beat));
            beatBefore = beat;
            if (std::abs (b - a) > getWidth() / 3)
                repaint();
            else
                repaint (juce::Rectangle<int>::leftTopRightBottom (std::min (a, b) - 16, 0, std::max (a, b) + 16, getHeight()));
        }
    }
    void resized() override { stale = true; }
    void mouseUp (const juce::MouseEvent& e) override
    {
        // the nearest curve is chosen
        if (e.mouseWasClicked() && overName (e))
            return owner.askName();
        if (e.mouseWasClicked())
            if (const int i = nearest (e); i >= 0)
                owner.select (i);
    }
    bool overName (const juce::MouseEvent& e) const { return e.y < 42 && e.position.x > plot().getX() + 36 && e.position.x < plot().getX() + 400 && owner.only < 0; }
    void mouseMove (const juce::MouseEvent& e) override { setMouseCursor (overName (e) || nearest (e) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
    int nearest (const juce::MouseEvent& e) const
    {
        if (owner.score == nullptr)
            return -1;
        const double beat = beatOf (e.position.x);
        int best = -1;
        double near = 24;
        for (const int i : owner.heardLines())
            for (int d = -24; d <= 24; ++d) // (half pixels: a steep one is as easy to hit as a flat one)
            {
                const double x = beat + d * .5 / std::max (1.0f, plot().getWidth()) * owner.mine.beats();
                if (x < 0 || x >= owner.mine.beats())
                    continue;
                double y = 0, v = 0;
                owner.score->at (i, &x, 1, &y, &v);
                if (const double off = std::isnan (y) ? 1e9 : std::hypot (yOf (y * heightOf (i)) - e.position.y, d * .5); off < near)
                {
                    near = off;
                    best = i;
                }
            }
        return best;
    }
    void paint (juce::Graphics& g) override
    {
        const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        const int w = juce::jmax (1, juce::roundToInt (static_cast<float> (getWidth()) * scale)), h = juce::jmax (1, juce::roundToInt (static_cast<float> (getHeight()) * scale));
        if (stale || dim.getWidth() != w || dim.getHeight() != h)
        {
            const auto began = juce::Time::getMillisecondCounterHiRes();
            const auto type = g.getInternalContext().getPreferredImageTypeForTemporaryImages();
            trace();
            for (const bool full : { false, true })
            {
                auto& im = full ? bright : dim;
                im = juce::Image (juce::Image::RGB, w, h, false, *type);
                juce::Graphics gg (im);
                gg.addTransform (juce::AffineTransform::scale (scale));
                draw (gg, full);
            }
            stale = false;
            ms = juce::Time::getMillisecondCounterHiRes() - began;
        }
        const auto all = getLocalBounds().toFloat();
        if (! beatBefore)
        {
            g.drawImage (bright, all);
            return;
        }
        // what has been played is lit, what is to come waits
        const float x = xOf (*beatBefore);
        {
            const juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (0, 0, juce::roundToInt (x), getHeight());
            g.drawImage (bright, all);
        }
        {
            const juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (juce::roundToInt (x), 0, getWidth(), getHeight());
            g.drawImage (dim, all);
        }
        g.setColour (colours::ink.withAlpha (.25f));
        g.fillRect (x - .5f, plot().getY(), 1.0f, plot().getHeight());
        if (owner.score != nullptr)
            for (const int i : shownNow())
            {
                double y = 0, v = 0;
                const double b = *beatBefore;
                owner.score->at (i, &b, 1, &y, &v);
                if (std::isnan (y))
                    continue;
                const float py = yOf (y * heightOf (i)), big = 5 + 9 * static_cast<float> (v);
                g.setColour (colourOf (i).withAlpha (.28f));
                g.fillEllipse (juce::Rectangle<float> (2 * big, 2 * big).withCentre ({ x, py }));
                g.setColour (juce::Colours::white);
                g.fillEllipse (juce::Rectangle<float> (7, 7).withCentre ({ x, py }));
                g.setColour (colourOf (i));
                g.drawEllipse (juce::Rectangle<float> (7, 7).withCentre ({ x, py }), 1.5f);
            }
    }
    double ms = 0;

private:
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().withTrimmedLeft (44).withTrimmedRight (22).withTrimmedTop (64).withTrimmedBottom (26); }
    float xOf (double beat) const { return plot().getX() + static_cast<float> (beat / owner.mine.beats()) * plot().getWidth(); }
    double beatOf (float x) const { return static_cast<double> ((x - plot().getX()) / plot().getWidth()) * owner.mine.beats(); }
    float yOf (double height) const { return plot().getBottom() - static_cast<float> ((std::clamp (height, -500.0, 500.0) - low) / (high - low)) * plot().getHeight(); }
    // (a raw wave is only 1 high: drawn an octave tall)
    double heightOf (int line) const { return owner.mine.lines[static_cast<size_t> (line)].sound == graph::Sound::wave ? 12.0 : 1.0; }
    std::vector<int> shownNow() const
    {
        auto v = owner.heardLines();
        if (const int n = owner.shownLines(); n < static_cast<int> (v.size()))
            v.resize (static_cast<size_t> (std::max (0, n)));
        return v;
    }

    struct Stroke { int line; int level; juce::Path path; };
    // the curves as lines, in parts that are about as loud
    void trace()
    {
        strokes.clear();
        low = -14;
        high = 14;
        if (owner.score == nullptr)
            return;
        constexpr int per = 6;
        const int n = std::max (1, static_cast<int> (plot().getWidth())) * per;
        std::vector<double> x (static_cast<size_t> (n));
        for (int i = 0; i < n; ++i)
            x[static_cast<size_t> (i)] = (i + .5) / n * owner.mine.beats();
        struct One { int line; std::vector<double> y, v; };
        std::vector<One> all;
        // (the heights of every line that is on, so that nothing jumps while they come in one by one)
        for (int i = 0; i < static_cast<int> (owner.mine.lines.size()); ++i)
        {
            if (! owner.mine.lines[static_cast<size_t> (i)].on && i != owner.only)
                continue;
            One o { i, std::vector<double> (x.size()), std::vector<double> (x.size()) };
            owner.score->at (i, x.data(), n, o.y.data(), o.v.data());
            for (auto& y : o.y)
                if (! std::isnan (y))
                {
                    y *= heightOf (i);
                    low = std::min (low, std::max (y, -60.0) - 3);
                    high = std::max (high, std::min (y, 72.0) + 3);
                }
            all.push_back (std::move (o));
        }
        const auto shown = shownNow();
        for (auto& o : all)
        {
            if (std::find (shown.begin(), shown.end(), o.line) == shown.end())
                continue;
            const auto levelAt = [&] (size_t i) { return std::min (4, static_cast<int> (o.v[i] * 5)); };
            const float px = plot().getWidth() / static_cast<float> (n);
            std::array<juce::Path, 5> paths;
            int level = -1;
            juce::Point<float> last;
            for (size_t i = 0; i < x.size(); ++i)
            {
                if (std::isnan (o.y[i]))
                {
                    level = -1;
                    continue;
                }
                const juce::Point<float> p (plot().getX() + (static_cast<float> (i) + .5f) * px, yOf (o.y[i]));
                bool jump = false;
                if (level >= 0 && i > 1 && i + 1 < x.size())
                {
                    const auto step = [&] (size_t a) { return std::isnan (o.y[a]) || std::isnan (o.y[a - 1]) ? 0.0 : std::abs (o.y[a] - o.y[a - 1]); };
                    jump = step (i) > .9 && step (i) > 5 * std::max (step (i - 1), step (i + 1));
                }
                const int now = levelAt (i);
                auto& to = paths[static_cast<size_t> (now)];
                if (level < 0 || jump)
                    to.startNewSubPath (p);
                else if (now != level)
                {
                    to.startNewSubPath (last);
                    to.lineTo (p);
                }
                // (a flat stretch needs no points in between)
                else if (i + 1 < x.size() && ! std::isnan (o.y[i + 1]) && levelAt (i + 1) == now && std::abs (o.y[i] - o.y[i - 1]) < 1e-9 && std::abs (o.y[i + 1] - o.y[i]) < 1e-9)
                {
                    last = p;
                    continue;
                }
                else
                    to.lineTo (p);
                level = now;
                last = p;
            }
            for (int k = 0; k < 5; ++k)
                if (! paths[static_cast<size_t> (k)].isEmpty())
                    strokes.push_back ({ o.line, k, std::move (paths[static_cast<size_t> (k)]) });
        }
    }

    void draw (juce::Graphics& g, bool full) const
    {
        const auto r = plot();
        g.fillAll (juce::Colour (0xff14171c));
        // octaves and beats
        const auto small = font (Face::interRegular, 11.5f);
        g.setFont (small);
        for (int o = static_cast<int> (std::ceil (low / 12)) * 12; o <= high; o += 12)
        {
            const float y = yOf (o);
            g.setColour (colours::line.withAlpha (o == 0 ? 0.0f : .38f));
            g.fillRect (r.getX(), y, r.getWidth(), 1.0f);
            const int note = owner.tune.root() + o;
            g.setColour (colours::dim);
            g.drawText (model::noteNames()[static_cast<size_t> ((note % 12 + 12) % 12)] + juce::String (static_cast<int> (std::floor (note / 12.0)) - 1), juce::Rectangle<float> (4, y - 8, 34, 16), juce::Justification::centredRight, false);
        }
        const int beats = static_cast<int> (owner.mine.beats());
        const bool every = r.getWidth() / static_cast<float> (beats) > 26;
        for (int b = 0; b <= beats; ++b)
        {
            g.setColour (colours::line.withAlpha (b % 4 == 0 ? .75f : .3f));
            g.fillRect (xOf (b), r.getY(), 1.0f, r.getHeight());
            if (every || b % 4 == 0)
            {
                g.setColour (colours::dim);
                g.drawText (juce::String (b), juce::Rectangle<float> (xOf (b) - 15, r.getBottom() + 5, 30, 16), juce::Justification::centred, false);
            }
        }
        // the axes
        g.setColour (colours::ink.withAlpha (.7f));
        const float zero = yOf (0);
        g.drawArrow ({ r.getX(), zero, r.getRight() + 14, zero }, 1.2f, 7, 8);
        g.drawArrow ({ r.getX(), r.getBottom(), r.getX(), r.getY() - 14 }, 1.2f, 7, 8);
        const auto letter = juce::Font (juce::FontOptions ("Georgia", 15, juce::Font::italic));
        g.setFont (letter);
        g.drawText ("x", juce::Rectangle<float> (r.getRight() + 2, zero + 4, 18, 18), juce::Justification::centred, false);
        g.drawText ("y", juce::Rectangle<float> (r.getX() + 8, r.getY() - 22, 18, 18), juce::Justification::centredLeft, false);
        // y = hardtekk
        {
            juce::AttributedString a;
            const auto big = juce::Font (juce::FontOptions ("Georgia", 30, juce::Font::italic));
            const auto shown = shownNow();
            juce::String title = owner.mine.title.isEmpty() ? juce::String ("music") : owner.mine.title.toLowerCase();
            if (owner.only >= 0 && owner.only < static_cast<int> (owner.mine.lines.size()))
                title = owner.mine.lines[static_cast<size_t> (owner.only)].name.toLowerCase();
            a.append ("y = ", big, colours::ink);
            a.append (title, big.boldened(), owner.only >= 0 ? colourOf (owner.only) : colours::coral);
            a.setWordWrap (juce::AttributedString::none);
            a.draw (g, juce::Rectangle<float> (r.getX() + 40, 6, r.getWidth() - 40, 40));
            if (owner.building && owner.playing)
            {
                g.setColour (colours::ink);
                g.setFont (font (Face::groteskBold, 20));
                g.drawText (juce::String (shown.size()) + "/" + juce::String (owner.heardLines().size()), juce::Rectangle<float> (r.getX() + 40, 10, r.getWidth() - 44, 30), juce::Justification::centredRight, false);
            }
            // the equation being looked at, or the one that just came in
            const int which = owner.building && owner.playing && ! shown.empty() ? shown.back() : owner.only >= 0 ? owner.only : owner.chosen;
            if (which >= 0 && which < static_cast<int> (owner.mine.lines.size()))
            {
                g.setFont (juce::Font (juce::FontOptions ("Georgia", 14.5f, juce::Font::italic)));
                g.setColour (colourOf (which));
                g.drawText (u ("y") + sub (which + 1) + " = " + owner.mine.lines[static_cast<size_t> (which)].y, juce::Rectangle<float> (r.getX() + 40, 42, r.getWidth() - 44, 20), juce::Justification::centredLeft, true);
            }
        }
        g.reduceClipRegion (r.expanded (3).toNearestInt());
        for (const bool front : { false, true })
            for (auto& s : strokes)
                if ((s.line == owner.chosen) == front)
                {
                    const float loud = .3f + .7f * static_cast<float> (s.level) / 4;
                    g.setColour (colourOf (s.line).withAlpha (loud * (full ? 1.0f : .3f)));
                    g.strokePath (s.path, juce::PathStrokeType ((s.line == owner.chosen ? 2.6f : 2.0f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
        if (owner.mine.lines.empty())
        {
            const auto box = r.toNearestInt().withSizeKeepingCentre (std::min (330, static_cast<int> (r.getWidth()) - 20), 76);
            g.setColour (colours::bg1.withAlpha (.95f));
            g.fillRoundedRectangle (box.toFloat(), 8);
            g.setColour (colours::ink.withAlpha (.75f));
            g.setFont (font (Face::interRegular, 13));
            g.drawFittedText ("Add a line and type an equation, pick one of the Examples, or ask the assistant: \"make a drill beat\".", box.reduced (14, 8), juce::Justification::centred, 3);
        }
    }

    GraphView& owner;
    juce::Image dim, bright;
    bool stale = true;
    std::vector<Stroke> strokes;
    double low = -14, high = 14;
    std::optional<double> beatBefore;
    int shownBefore = -1;
};

// ---------------------------------------------------------------------------------------------------------------- one line
class GraphView::Row final : public juce::Component
{
public:
    Row (GraphView& v, int i) : owner (v), index (i)
    {
        text.setMultiLine (true, true);
        text.setReturnKeyStartsNewLine (false);
        text.setInputRestrictions (2000);
        text.setFont (font (Face::interMedium, 15));
        text.setIndents (8, 7);
        text.setScrollbarsShown (false);
        text.setTextToShowWhenEmpty ("Type an equation, like 7sin(pi x)", colours::dim.withAlpha (.8f));
        text.setTitle ("Equation " + juce::String (i + 1));
        text.setText (line().y, juce::dontSendNotification);
        text.onTextChange = [this]
        {
            owner.lastTyped = &text;
            owner.typed (index, false, text.getText().replaceCharacters ("\r\n", "  "));
        };
        text.onReturnKey = [this] { owner.saveNow(); owner.play (owner.only); };
        text.onEscapeKey = [this] { owner.grabKeyboardFocus(); };
        text.onFocusLost = [this]
        {
            if (const auto n = neat (line().y); n != line().y && owner.typedScore->problem (index).isEmpty())
            {
                line().y = n;
                text.setText (n, juce::dontSendNotification);
                owner.reread();
            }
            owner.saveNow();
        };
        text.addMouseListener (this, false);
        on.setTooltip ("On or off");
        on.onClick = [this] { line().on = ! line().on; owner.changed(); };
        solo.setTooltip ("Hear only this line");
        solo.onClick = [this] { owner.select (index); owner.playing && owner.only == index ? owner.stop() : owner.play (index); };
        more.setTooltip ("Into the beat, copy, move, delete");
        more.onClick = [this] { owner.select (index); owner.lineMenu (index, more); };
        sound.setTooltip ("Makes it heard wherever its curve is drawn, by changing How loud");
        sound.onClick = [this]
        {
            owner.saveNow();
            owner.select (index);
            graph::makeAudible (owner.mine, index, owner.tune);
            owner.changed();
        };
        for (auto* c : std::initializer_list<juce::Component*> { &on, &text, &solo, &more })
            addAndMakeVisible (c);
        addChildComponent (sound);
    }
    graph::Line& line() const { return owner.mine.lines[static_cast<size_t> (index)]; }
    int heightFor (int width) const
    {
        const float room = static_cast<float> (width - 46 - 74 - 22);
        juce::AttributedString s (text.getText());
        s.setFont (font (Face::interMedium, 15));
        juce::TextLayout l;
        l.createLayout (s, std::max (40.0f, room));
        const int n = std::clamp (l.getNumLines(), 1, 4);
        return 30 + n * 19 + 13 + (silent ? 8 : 0);
    }
    void resized() override
    {
        auto r = getLocalBounds().withTrimmedBottom (6).reduced (6, 5);
        auto left = r.removeFromLeft (36);
        on.setBounds (left.removeFromTop (30).withSizeKeepingCentre (28, 28));
        auto right = r.removeFromRight (66);
        right = right.removeFromTop (30);
        solo.setBounds (right.removeFromLeft (32).withSizeKeepingCentre (28, 26));
        more.setBounds (right.withSizeKeepingCentre (28, 26));
        r.removeFromLeft (4);
        note = r.removeFromBottom (silent ? 25 : 17).withTrimmedLeft (8).withRight (getWidth() - 12);
        sound.setBounds (note.withLeft (note.getRight() - 104).withTrimmedTop (2));
        text.setBounds (r);
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().withTrimmedBottom (6).toFloat();
        g.setColour (owner.chosen == index ? juce::Colour (0xff2b313b) : juce::Colour (0xff22262e));
        g.fillRoundedRectangle (r, 8);
        g.setColour (colourOf (index).withAlpha (line().on ? 1.0f : .3f));
        g.fillRoundedRectangle (r.withWidth (4), 2);
        const auto trouble = owner.typedScore != nullptr ? owner.typedScore->problem (index) : juce::String();
        g.setFont (font (Face::interRegular, 12));
        // (a curve can be drawn where nothing is heard: say why)
        if (silent)
        {
            g.setColour (juce::Colour (0xfff2b84b));
            g.drawText ("Silent from beat " + juce::String (silent->first, 1).replace (".0", "") + " to " + juce::String (silent->second, 1).replace (".0", ""), note.withRight (sound.getX() - 6), juce::Justification::centredLeft, true);
            return;
        }
        g.setColour (trouble.isNotEmpty() ? colours::coral : colours::dim);
        g.drawText (trouble.isNotEmpty() ? trouble : line().name + (line().name.isEmpty() ? "" : u (" · ")) + graph::sounds()[static_cast<size_t> (line().sound)].name + (line().on ? "" : u (" · off")), note, juce::Justification::centredLeft, true);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        owner.select (index);
        if (e.mods.isPopupMenu() && e.eventComponent == this)
            owner.lineMenu (index, more);
    }
    void show()
    {
        on.colour = colourOf (index);
        on.lit = line().on;
        on.number = index + 1;
        const bool now = owner.playing && owner.only == index;
        if (solo.playing != now)
        {
            solo.playing = now;
            solo.repaint();
        }
        const bool was = silent.has_value();
        silent = line().on && owner.typedScore != nullptr ? owner.typedScore->silentPart (index) : std::nullopt;
        sound.setVisible (silent.has_value());
        if (was != silent.has_value())
        {
            owner.rowsMoved = true;
            resized();
        }
        on.repaint();
        repaint();
    }
    juce::TextEditor text;
    juce::TextButton sound { "Make it sound" };

private:
    std::optional<std::pair<double, double>> silent; // (drawn but not heard)
    struct Dot final : juce::Button
    {
        Dot() : juce::Button ("On or off") {}
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            const auto r = getLocalBounds().toFloat().reduced (2);
            g.setColour (lit ? colour : colours::line);
            lit ? g.fillEllipse (r) : g.drawEllipse (r.reduced (1), 1.6f);
            if (over)
            {
                g.setColour (juce::Colours::white.withAlpha (.12f));
                g.fillEllipse (r);
            }
            g.setColour (lit ? juce::Colour (0xff14171c) : colours::dim);
            g.setFont (juce::Font (juce::FontOptions ("Georgia", 14, juce::Font::bold | juce::Font::italic)));
            g.drawText (juce::String (number), r, juce::Justification::centred, false);
        }
        juce::Colour colour;
        bool lit = true;
        int number = 1;
    } on;
    struct Small final : juce::Button
    {
        explicit Small (bool d) : juce::Button (d ? "More" : "Hear it"), dots (d) {}
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            const auto r = getLocalBounds().toFloat();
            if (over || playing)
            {
                g.setColour (juce::Colour (0xff3d4552));
                g.fillRoundedRectangle (r, 6);
            }
            g.setColour (over || playing ? colours::ink : colours::dim);
            const auto c = r.getCentre();
            juce::Path p;
            if (dots)
                for (const float d : { -6.0f, 0.0f, 6.0f })
                    p.addEllipse (juce::Rectangle<float> (3.4f, 3.4f).withCentre (c.translated (d, 0)));
            else if (playing)
                p.addRoundedRectangle (juce::Rectangle<float> (10, 10).withCentre (c), 1.5f);
            else
                p.addTriangle (c.x - 4, c.y - 6, c.x - 4, c.y + 6, c.x + 6.5f, c.y);
            g.fillPath (p);
        }
        bool dots, playing = false;
    } solo { false }, more { true };
    GraphView& owner;
    int index;
    juce::Rectangle<int> note;
};

// ---------------------------------------------------------------------------------------------------- the chosen line's sound
class GraphView::Details final : public juce::Component
{
public:
    explicit Details (GraphView& v) : owner (v)
    {
        for (size_t i = 0; i < graph::sounds().size(); ++i)
        {
            auto* b = chips.add (new juce::TextButton (graph::sounds()[i].name));
            b->setTooltip (graph::sounds()[i].about);
            b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff5fd6bd).withAlpha (.4f));
            b->onClick = [this, i] { change ([i] (graph::Line& l) { l.sound = static_cast<graph::Sound> (i); }); };
            addAndMakeVisible (b);
        }
        loud.setFont (font (Face::interMedium, 14));
        loud.setIndents (8, 5);
        loud.setTextToShowWhenEmpty ("Always full. Try e^(-5{x})", colours::dim.withAlpha (.8f));
        loud.setInputRestrictions (2000);
        loud.setTitle ("How loud");
        loud.setTooltip ("How loud it is, from 0 to 1, as an equation of its own");
        loud.onTextChange = [this] { owner.lastTyped = &loud; owner.typed (owner.chosen, true, loud.getText()); };
        loud.onReturnKey = [this] { owner.saveNow(); owner.play (owner.only); };
        loud.onEscapeKey = [this] { owner.grabKeyboardFocus(); };
        loud.onFocusLost = [this] { owner.saveNow(); };
        for (auto [s, title, about] : { std::tuple { &volume, "Volume", "How loud this line is next to the others" }, { &grit, "Grit", "Breaks the sound up: a little for warmth, a lot for hardtekk kicks" } })
        {
            s->setSliderStyle (juce::Slider::LinearHorizontal);
            s->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            s->setRange (0, 1, .01);
            s->setTitle (title);
            s->setTooltip (about);
            addAndMakeVisible (s);
        }
        volume.onValueChange = [this] { change ([this] (graph::Line& l) { l.volume = volume.getValue(); }, true); };
        grit.onValueChange = [this] { change ([this] (graph::Line& l) { l.grit = grit.getValue(); }, true); };
        key.setTooltip ("In key: the curve steps from note to note of your song's key. Off: it slides freely.");
        key.setClickingTogglesState (true);
        key.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff5fd6bd).withAlpha (.4f));
        key.onClick = [this] { change ([this] (graph::Line& l) { l.inKey = key.getToggleState(); }); };
        use.setTooltip ("This line as one looping sound, exactly as it is here. It follows the song's tempo.");
        use.onClick = [this] { owner.useLines ({ owner.chosen }); };
        notes.setTooltip ("This line as notes you can change in the piano roll, played with its own sound");
        notes.onClick = [this] { owner.notesOf ({ owner.chosen }); };
        for (auto* c : std::initializer_list<juce::Component*> { &loud, &key, &use, &notes })
            addAndMakeVisible (c);
    }
    void show()
    {
        const bool any = owner.chosen >= 0 && owner.chosen < static_cast<int> (owner.mine.lines.size());
        setVisible (any);
        if (! any)
            return;
        const auto& l = owner.mine.lines[static_cast<size_t> (owner.chosen)];
        for (int i = 0; i < chips.size(); ++i)
            chips[i]->setToggleState (i == static_cast<int> (l.sound), juce::dontSendNotification);
        if (loud.getText() != l.loud)
            loud.setText (l.loud, juce::dontSendNotification);
        volume.setValue (l.volume, juce::dontSendNotification);
        grit.setValue (l.grit, juce::dontSendNotification);
        const bool pitched = l.sound != graph::Sound::noise && l.sound != graph::Sound::wave;
        key.setToggleState (l.inKey && pitched, juce::dontSendNotification);
        key.setEnabled (pitched);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xff1f232a));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 9);
        if (owner.chosen < 0 || owner.chosen >= static_cast<int> (owner.mine.lines.size()))
            return;
        g.setColour (colourOf (owner.chosen));
        g.setFont (font (Face::interSemiBold, 14));
        const auto& l = owner.mine.lines[static_cast<size_t> (owner.chosen)];
        g.drawText (u ("y") + sub (owner.chosen + 1) + "  " + l.name, 12, 6, getWidth() - 24, 22, juce::Justification::centredLeft, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 12.5f));
        for (auto& [r, t] : labels)
            g.drawText (t, r, juce::Justification::centredLeft, false);
    }
    static constexpr int height = 218;
    void resized() override
    {
        labels.clear();
        auto r = getLocalBounds().reduced (12, 6);
        r.removeFromTop (24);
        for (int row = 0; row < 2; ++row)
        {
            auto line = r.removeFromTop (27);
            const int n = row == 0 ? 5 : 4, from = row == 0 ? 0 : 5;
            for (int i = 0; i < n; ++i)
                chips[from + i]->setBounds (line.removeFromLeft (line.getWidth() / (n - i)).withTrimmedRight (i + 1 < n ? 4 : 0).withTrimmedBottom (4));
        }
        r.removeFromTop (4);
        auto line = r.removeFromTop (29);
        labels.emplace_back (line.removeFromLeft (66), "How loud");
        loud.setBounds (line);
        r.removeFromTop (6);
        line = r.removeFromTop (26);
        labels.emplace_back (line.removeFromLeft (50), "Volume");
        volume.setBounds (line.removeFromLeft (line.getWidth() / 2 - 24));
        line.removeFromLeft (10);
        labels.emplace_back (line.removeFromLeft (28), "Grit");
        grit.setBounds (line);
        r.removeFromTop (8);
        line = r.removeFromTop (30);
        const int w = (line.getWidth() - 12) / 3;
        key.setBounds (line.removeFromLeft (w - 26));
        line.removeFromLeft (6);
        notes.setBounds (line.removeFromLeft (w + 8));
        line.removeFromLeft (6);
        use.setBounds (line);
    }

private:
    void change (const std::function<void (graph::Line&)>& f, bool gesture = false)
    {
        if (owner.chosen < 0 || owner.chosen >= static_cast<int> (owner.mine.lines.size()))
            return;
        f (owner.mine.lines[static_cast<size_t> (owner.chosen)]);
        owner.changed (gesture);
    }
    GraphView& owner;
    juce::OwnedArray<juce::TextButton> chips;
    juce::TextEditor loud;
    juce::Slider volume, grit;
    juce::TextButton key { "In key" }, use { "As one loop" }, notes { "To the piano roll" };
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> labels;
};

// ---------------------------------------------------------------------------------------------------------------- the window
GraphView::GraphView (GraphHost h) : host (std::move (h)), maker (std::make_shared<Maker>())
{
    curves = std::make_unique<Curves> (*this);
    details = std::make_unique<Details> (*this);
    playButton.getProperties().set ("primary", true);
    playButton.setTooltip ("Plays the graph over and over. If your song is playing too, it stays in time with it. Enter does the same.");
    playButton.onClick = [this] { playing && only < 0 && ! building ? stop() : play(); };
    buildButton.setTooltip ("Starts with the first line and adds one more every time round");
    buildButton.onClick = [this] { playing && building ? stop() : play (-1, true); };
    examples.setTooltip ("Whole beats made of equations, to play with");
    examples.onClick = [this] { examplesMenu(); };
    clearAll.setComponentID ("clearGraph");
    clearAll.setTooltip ("Removes every equation, so you can start from nothing. Undo brings them back.");
    clearAll.onClick = [this] { clear(); };
    help.setTooltip ("What you can write. Click one to put it in the equation you are typing.");
    help.onClick = [this] { helpMenu(); };
    bars.setTooltip ("How long it is before it starts over");
    bars.onChange = [this] (int i)
    {
        mine.bars = 1 << i;
        bars.setChosen (i);
        changed();
    };
    tempo.onClick = [this] { if (host.setTempo) host.setTempo (mine.madeFor); };
    useAll.setComponentID ("useAll");
    useAll.setTooltip ("Every line that is on, as notes in the piano roll, in a new pattern. Each keeps its own sound.");
    useAll.onClick = [this]
    {
        std::vector<int> all;
        for (int i = 0; i < static_cast<int> (mine.lines.size()); ++i)
            if (mine.lines[static_cast<size_t> (i)].on)
                all.push_back (i);
        notesOf (all);
    };
    addLine.onClick = [this] { addMenu(); };
    listView.setViewedComponent (&list, false);
    listView.setScrollBarsShown (true, false);
    for (int i = 0; i < 4; ++i)
    {
        auto* s = sliders.add (new juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight));
        s->setRange (-12, 12, .1);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 20);
        s->setDoubleClickReturnValue (true, 1);
        s->setTitle (juce::String::charToString (static_cast<juce::juce_wchar> ('a' + i)));
        s->onValueChange = [this, s, i] { mine.sliders[static_cast<size_t> (i)] = s->getValue(); changed (true); };
        addChildComponent (s);
    }
    list.addAndMakeVisible (addLine);
    for (auto* c : std::initializer_list<juce::Component*> { &playButton, &buildButton, &examples, &help, &clearAll, &bars, &tempo, &useAll, curves.get(), &listView, details.get() })
        addAndMakeVisible (c);
    setWantsKeyboardFocus (true);
    rebuild();
    startTimerHz (4);
}

GraphView::~GraphView()
{
    ++maker->newest;
    maker->pool.removeAllJobs (true, 5000);
}

void GraphView::refresh()
{
    tuneOld = true;
    const auto v = host.load ? host.load() : juce::var();
    const auto text = js::truthy (v) ? js::toJson (v) : juce::String();
    if (text == saved)
        return;
    saved = text;
    mine = js::truthy (v) ? graph::Sheet::from (v) : graph::Sheet();
    if (graph::outgrown (mine))
        mine.title = {};
    good.clear();
    saveAt = 0;
    rebuild();
    if (playing)
        make();
}

void GraphView::rebuild()
{
    chosen = std::clamp (chosen, mine.lines.empty() ? -1 : 0, static_cast<int> (mine.lines.size()) - 1);
    if (only >= static_cast<int> (mine.lines.size()))
        only = -1;
    rows.clear();
    for (int i = 0; i < static_cast<int> (mine.lines.size()); ++i)
    {
        rows.push_back (std::make_unique<Row> (*this, i));
        list.addAndMakeVisible (*rows.back());
    }
    bars.setChosen (mine.bars == 1 ? 0 : mine.bars == 2 ? 1 : 2);
    for (int i = 0; i < 4; ++i)
        sliders[i]->setValue (mine.sliders[static_cast<size_t> (i)], juce::dontSendNotification);
    reread();
    resized();
}

void GraphView::reread()
{
    typedScore = std::make_shared<const graph::Score> (mine, tune);
    auto heard = mine;
    good.resize (mine.lines.size());
    for (size_t i = 0; i < mine.lines.size(); ++i)
    {
        if (graph::Formula (mine.lines[i].y, static_cast<int> (i)).problem().isEmpty())
            good[i].first = mine.lines[i].y;
        if (graph::Formula (mine.lines[i].loud, static_cast<int> (i)).problem().isEmpty())
            good[i].second = mine.lines[i].loud;
        heard.lines[i].y = good[i].first;
        heard.lines[i].loud = good[i].second;
    }
    score = std::make_shared<const graph::Score> (heard, tune);
    for (auto& r : rows)
        r->show();
    details->show();
    bool moved = std::exchange (rowsMoved, false);
    for (int i = 0; i < 4; ++i)
        if (const bool want = score->usesSlider (i); sliders[i]->isVisible() != want)
        {
            sliders[i]->setVisible (want);
            moved = true;
        }
    const bool other = mine.madeFor > 0 && std::abs (mine.madeFor - tune.bpm) > .5;
    nameTempo();
    if (tempo.isVisible() != other)
    {
        tempo.setVisible (other);
        moved = true;
    }
    for (auto* b : { &useAll, &playButton, &buildButton })
        b->setEnabled (! mine.lines.empty());
    clearAll.setEnabled (! mine.lines.empty() || mine.title.isNotEmpty());
    if (moved)
        resized();
    curves->redraw();
    repaint (aboutArea);
}

void GraphView::changed (bool gesture)
{
    if (graph::outgrown (mine)) // ("hardtekk" over something else is no help)
        mine.title = {};
    reread();
    if (host.save)
    {
        const auto v = mine.toVar();
        saved = js::toJson (v);
        saveAt = 0;
        host.save (v, gesture);
    }
    if (playing)
        makeAt = juce::Time::getMillisecondCounter() + 30;
}

void GraphView::typed (int line, bool loudness, const juce::String& text)
{
    if (line < 0 || line >= static_cast<int> (mine.lines.size()))
        return;
    auto& l = mine.lines[static_cast<size_t> (line)];
    (loudness ? l.loud : l.y) = text;
    if (graph::outgrown (mine))
        mine.title = {};
    reread();
    if (! loudness)
        resized(); // (a longer one gets more room)
    const auto now = juce::Time::getMillisecondCounter();
    saveAt = now + 900;
    if (playing)
        makeAt = now + 180;
}

void GraphView::saveNow()
{
    if (saveAt == 0)
        return;
    saveAt = 0;
    const auto v = mine.toVar();
    if (const auto text = js::toJson (v); text != saved && host.save)
    {
        saved = text;
        host.save (v, false);
    }
}

void GraphView::select (int line)
{
    if (chosen != line)
    {
        chosen = line;
        for (auto& r : rows)
            r->show();
        details->show();
        curves->redraw();
    }
    // (its row comes into view, also when it was chosen before)
    if (line >= 0 && line < static_cast<int> (rows.size()))
    {
        const auto b = rows[static_cast<size_t> (line)]->getBounds();
        if (b.getY() < listView.getViewPositionY())
            listView.setViewPosition (0, b.getY());
        else if (b.getBottom() > listView.getViewPositionY() + listView.getHeight())
            listView.setViewPosition (0, b.getBottom() - listView.getHeight());
    }
}

std::vector<int> GraphView::heardLines() const
{
    if (only >= 0)
        return { only };
    std::vector<int> v;
    for (int i = 0; i < static_cast<int> (mine.lines.size()); ++i)
        if (mine.lines[static_cast<size_t> (i)].on)
            v.push_back (i);
    return v;
}
int GraphView::shownLines() const
{
    const int all = static_cast<int> (heardLines().size());
    if (! building || ! playing || ! host.played)
        return all;
    return std::min (all, static_cast<int> (host.played() / std::max<size_t> (1, loopSamples)) + 1);
}
double GraphView::beatNow() const
{
    const auto at = host.played ? host.played() % std::max<size_t> (1, loopSamples) : 0;
    return static_cast<double> (at) / static_cast<double> (std::max<size_t> (1, loopSamples)) * mine.beats();
}

void GraphView::play (int onlyLine, bool buildUp)
{
    only = onlyLine;
    building = buildUp && only < 0;
    std::optional<double> from = 0.0;
    if (! building && host.songBeat)
        if (const auto b = host.songBeat())
            from = b;
    playing = true;
    startedAt = juce::Time::getMillisecondCounter();
    refresh();
    make (from);
    for (auto& r : rows)
        r->show();
    playButton.setButtonText (only < 0 && ! building ? "Stop" : "Play");
    buildButton.setButtonText (building ? "Stop" : "Build up");
    curves->redraw();
}

void GraphView::stop()
{
    playing = false;
    makeAt = 0;
    ++maker->newest; // (one on its way isn't played)
    if (host.stop)
        host.stop();
    only = -1;
    building = false;
    playButton.setButtonText ("Play");
    buildButton.setButtonText ("Build up");
    for (auto& r : rows)
        r->show();
    curves->redraw();
}

// atBeat: from there; otherwise it carries on where it is
void GraphView::make (std::optional<double> atBeat)
{
    makeAt = 0;
    Maker::Job j { score, heardLines(), building, host.sampleRate ? host.sampleRate() : 48000.0 };
    std::vector<double> volumes;
    for (const int i : j.lines)
        volumes.push_back (mine.lines[static_cast<size_t> (i)].volume);
    const int mark = ++maker->newest;
    ++maker->waiting;
    maker->pool.addJob ([m = maker.get(), j, volumes, mark, atBeat, self = juce::Component::SafePointer<GraphView> (this)]
    {
        GraphHost::Loop out;
        size_t once = 0;
        if (m->newest == mark)
        {
            const auto parts = m->parts (j, mark);
            if (parts.size() == j.lines.size() && ! parts.empty())
            {
                once = parts.front()->size();
                std::vector<std::pair<const std::vector<float>*, double>> all;
                for (size_t i = 0; i < parts.size(); ++i)
                {
                    all.emplace_back (parts[i].get(), volumes[i]);
                    if (j.building || i + 1 == parts.size())
                    {
                        const auto x = graph::mix (all);
                        out.loopFrom = out.sound.size();
                        out.sound.insert (out.sound.end(), x.begin(), x.end());
                    }
                }
            }
        }
        --m->waiting;
        if (once == 0 && ! j.lines.empty())
            return;
        juce::MessageManager::callAsync ([self, out = std::move (out), once, mark, atBeat, sr = j.sampleRate]() mutable
        {
            if (self == nullptr || ! self->playing || self->maker->newest != mark || ! self->host.play)
                return;
            if (once == 0) // (every line is off)
                return self->host.stop ? self->host.stop() : void();
            const double beats = self->mine.beats(), now = atBeat ? std::fmod (std::max (0.0, *atBeat), beats) : self->beatNow();
            const size_t round = ! atBeat && self->building && self->host.played ? self->host.played() / std::max<size_t> (1, self->loopSamples) : 0;
            out.keepsPlace = ! atBeat.has_value();
            out.startAt = static_cast<size_t> (now / beats * static_cast<double> (once)) + round * once;
            if (out.startAt >= out.sound.size())
                out.startAt = out.loopFrom;
            self->loopSamples = once;
            self->rate = sr;
            self->startedAt = juce::Time::getMillisecondCounter();
            self->host.play (std::move (out));
        });
    });
}

bool GraphView::busy() const { return maker->waiting > 0 || makeAt != 0; }
double GraphView::drawMs() const { return curves->ms; }

void GraphView::timerCallback()
{
    // closed: it falls silent and only looks now and then whether it was opened (a hidden or minimised app plays on)
    const auto* frame = getParentComponent();
    const bool open = frame != nullptr && frame->isVisible() && isVisible();
    if (open != wasOpen)
    {
        wasOpen = open;
        startTimerHz (open ? 60 : 4);
        if (open)
            refresh();
        else
        {
            saveNow();
            if (playing)
                stop();
        }
    }
    if (! open)
        return;
    const auto now = juce::Time::getMillisecondCounter();
    if (std::exchange (tuneOld, false) && host.tune)
        if (const auto t = host.tune(); ! (t == tune))
        {
            const bool tempoToo = ! juce::approximatelyEqual (t.bpm, tune.bpm);
            tune = t;
            reread();
            if (playing)
                makeAt = now + (tempoToo ? 120 : 30);
        }
    if (saveAt != 0 && now >= saveAt)
        saveNow();
    if (makeAt != 0 && now >= makeAt)
        make();
    if (playing && ! busy() && now - startedAt > 400)
    {
        if (host.isPlaying && ! host.isPlaying())
            stop(); // (another sound took its place, or Stop was pressed)
        // the song plays too: in time with it, bar for bar
        else if (host.songBeat && ! building)
            if (const auto song = host.songBeat())
            {
                double off = std::fmod (beatNow() - *song, 4.0);
                off = off > 2 ? off - 4 : off < -2 ? off + 4 : off;
                if (std::abs (off) * 60 / tune.bpm > .05)
                    make (std::fmod (beatNow() - off + mine.beats(), mine.beats()));
            }
    }
    if (isShowing())
        curves->follow();
}

bool GraphView::handleKey (const juce::KeyPress& key)
{
    if (key == juce::KeyPress (juce::KeyPress::returnKey))
    {
        playing ? stop() : play();
        return true;
    }
    if (key == juce::KeyPress (juce::KeyPress::escapeKey) && playing)
    {
        stop();
        return true;
    }
    if ((key == juce::KeyPress (juce::KeyPress::upKey) || key == juce::KeyPress (juce::KeyPress::downKey)) && ! mine.lines.empty())
    {
        select (std::clamp (chosen + (key.getKeyCode() == juce::KeyPress::upKey ? -1 : 1), 0, static_cast<int> (mine.lines.size()) - 1));
        return true;
    }
    return false;
}

void GraphView::put (const graph::Sheet& s)
{
    saveNow();
    mine = s;
    chosen = 0;
    only = -1;
    good.clear();
    rebuild();
    changed();
}

void GraphView::clear()
{
    if (mine.lines.empty() && mine.title.isEmpty())
        return;
    stop();
    graph::Sheet s;
    s.bars = mine.bars;
    put (s);
    if (host.tell)
        host.tell ("The graph is empty");
}

void GraphView::open (const juce::String& example)
{
    for (auto& e : graph::examples())
        if (example.isNotEmpty() && e.title.equalsIgnoreCase (example))
            return put (e);
}

void GraphView::fixForTest (int line) { rows[static_cast<size_t> (line)]->sound.onClick(); }
void GraphView::typeForTest (int line, const juce::String& y) { rows[static_cast<size_t> (line)]->text.setText (y, true); }

void GraphView::examplesMenu()
{
    juce::PopupMenu m;
    for (auto& e : graph::examples())
        m.addItem (e.title + "  (" + juce::String (juce::roundToInt (e.madeFor)) + " BPM)", [this, &e] { put (e); });
    m.addSeparator();
    m.addItem ("Name this graph...", [this] { askName(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (examples));
}

void GraphView::askName()
{
    auto* w = new juce::AlertWindow ("Name of this graph", {}, juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", mine.title);
    w->addButton ("Name it", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, self = juce::Component::SafePointer<GraphView> (this)] (int r)
    {
        if (r == 0 || self == nullptr)
            return;
        mine.title = w->getTextEditorContents ("name").trim().substring (0, 60);
        changed();
    }), true);
}

void GraphView::helpMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("x is time in beats, y is the pitch in semitones. No value is silence.");
    for (auto& h : graph::Formula::help())
    {
        juce::PopupMenu::Item i (neat (h.write) + u ("   –   ") + h.gives);
        const auto text = neat (juce::String (h.write).upToFirstOccurrenceOf ("  or", false, false).replace ("... ", ""));
        i.setAction ([this, text]
        {
            if (lastTyped != nullptr && lastTyped->isShowing())
            {
                lastTyped->grabKeyboardFocus();
                lastTyped->insertTextAtCaret (text);
            }
            else if (chosen >= 0 && chosen < static_cast<int> (rows.size()))
            {
                auto& t = rows[static_cast<size_t> (chosen)]->text;
                t.grabKeyboardFocus();
                t.moveCaretToEnd();
                t.insertTextAtCaret ((t.isEmpty() ? "" : " + ") + text);
            }
        });
        m.addItem (std::move (i));
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (help));
}

void GraphView::addMenu()
{
    const auto add = [this] (const graph::Line& l)
    {
        if (mine.lines.size() >= graph::mostLines)
            return;
        saveNow();
        mine.lines.push_back (l);
        chosen = static_cast<int> (mine.lines.size()) - 1;
        rebuild();
        changed();
        listView.setViewPosition (0, list.getHeight());
    };
    juce::PopupMenu m;
    m.addItem ("An empty line", [this, add]
    {
        add ({ "", "", "", graph::Sound::triangle, .5, 0, true, true });
        rows.back()->text.grabKeyboardFocus();
    });
    m.addSeparator();
    for (auto& l : graph::starters())
        m.addItem (l.name, [add, &l] { add (l); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addLine));
}

void GraphView::lineMenu (int i, juce::Component& at)
{
    const auto lines = static_cast<int> (mine.lines.size());
    juce::PopupMenu m;
    m.addItem ("Add to the piano roll", [this, i] { notesOf ({ i }); });
    m.addItem ("Add to the beat as one loop", [this, i] { useLines ({ i }); });
    m.addSeparator();
    m.addItem ("Rename...", [this, i]
    {
        auto* w = new juce::AlertWindow ("Name of this line", {}, juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", mine.lines[static_cast<size_t> (i)].name);
        w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, i, self = juce::Component::SafePointer<GraphView> (this)] (int r)
        {
            if (r == 0 || self == nullptr || i >= static_cast<int> (mine.lines.size()))
                return;
            mine.lines[static_cast<size_t> (i)].name = w->getTextEditorContents ("name").trim().substring (0, 40);
            changed();
        }), true);
    });
    if (auto again = mine.lines[static_cast<size_t> (i)]; graph::repeat (again, mine.beats()))
        m.addItem ("Repeat it back to back", [this, i, again]
        {
            saveNow();
            mine.lines[static_cast<size_t> (i)] = again;
            rebuild();
            changed();
        });
    m.addItem ("Copy it an octave higher", lines < static_cast<int> (graph::mostLines), false, [this, i]
    {
        saveNow();
        auto c = mine.lines[static_cast<size_t> (i)];
        c.name = c.name + " up";
        c.y = "y" + juce::String (i + 1) + " + 12";
        mine.lines.push_back (c);
        chosen = static_cast<int> (mine.lines.size()) - 1;
        rebuild();
        changed();
    });
    m.addItem ("Copy it", lines < static_cast<int> (graph::mostLines), false, [this, i]
    {
        saveNow();
        mine.lines.push_back (mine.lines[static_cast<size_t> (i)]);
        chosen = static_cast<int> (mine.lines.size()) - 1;
        rebuild();
        changed();
    });
    m.addSeparator();
    m.addItem ("Delete", [this, i]
    {
        saveNow();
        mine.removeLine (i);
        good.clear();
        if (only == i)
            only = -1;
        rebuild();
        changed();
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (at));
}

void GraphView::useLines (std::vector<int> lines)
{
    saveNow();
    if (lines.empty() || ! host.useSounds)
        return;
    if (playing)
        stop();
    // (a line takes a few hundredths of a second)
    std::vector<GraphHost::Part> out;
    for (const int i : lines)
    {
        auto x = score->render (i, 44100);
        float top = 0;
        for (const float s : x)
            top = std::max (top, std::abs (s));
        if (top < 1e-4f)
            continue;
        const auto& l = mine.lines[static_cast<size_t> (i)];
        out.push_back ({ l.name.isNotEmpty() ? l.name : u ("y") + sub (i + 1), colourOf (i), std::move (x), l.volume });
    }
    host.useSounds (mine.title.isNotEmpty() ? mine.title : juce::String ("Graph"), mine.bars, std::move (out));
}

void GraphView::notesOf (const std::vector<int>& lines)
{
    saveNow();
    if (lines.empty() || ! host.useNotes)
        return;
    if (playing)
        stop();
    std::vector<GraphHost::Tune> out;
    for (const int i : lines)
    {
        if (i < 0 || i >= static_cast<int> (mine.lines.size()))
            continue;
        const auto& l = mine.lines[static_cast<size_t> (i)];
        if (auto v = graph::voices (*score, i); ! v.empty())
            out.push_back ({ l.name.isNotEmpty() ? l.name : u ("y") + sub (i + 1), colourOf (i), l.volume, std::move (v) });
    }
    host.useNotes (mine.title.isNotEmpty() ? mine.title : juce::String ("Graph"), mine.bars, std::move (out));
}

juce::String GraphView::about() const
{
    juce::String s;
    s << "x is time in beats, up is higher. The line at 0 is " << model::noteNames()[static_cast<size_t> (tune.root() % 12)] << tune.root() / 12 - 1 << ", your song's key note, and 12 is an octave. "
      << juce::roundToInt (tune.bpm) << " BPM.";
    return s;
}

void GraphView::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    g.setFont (font (Face::interRegular, 12.5f));
    g.setColour (colours::dim);
    g.drawFittedText (about(), aboutArea, juce::Justification::centredLeft, 2, 1.0f);
    g.setFont (juce::Font (juce::FontOptions ("Georgia", 16, juce::Font::italic)));
    for (int i = 0; i < 4; ++i)
        if (sliders[i]->isVisible())
        {
            g.setColour (colours::ink);
            g.drawText (juce::String::charToString (static_cast<juce::juce_wchar> ('a' + i)) + " =", sliders[i]->getBounds().translated (-28, 0).withWidth (28), juce::Justification::centredLeft, false);
        }
}

void GraphView::nameTempo()
{
    const auto bpm = juce::String (juce::roundToInt (mine.madeFor)) + " BPM";
    tempo.setButtonText (getWidth() < 960 ? bpm : "Set the song to " + bpm);
    tempo.setTooltip ("This beat is meant for " + bpm + ". Click to set the song to it.");
}

void GraphView::resized()
{
    nameTempo();
    auto r = getLocalBounds().reduced (12, 0);
    auto top = r.removeFromTop (topHeight).withSizeKeepingCentre (r.getWidth(), 30);
    const auto place = [&top] (juce::Component& c, int w) { c.setBounds (top.removeFromLeft (w)); top.removeFromLeft (8); };
    place (playButton, 74);
    place (buildButton, 82);
    top.removeFromLeft (6);
    place (examples, 88);
    place (help, 84);
    place (clearAll, 58);
    place (bars, getWidth() < 960 ? 144 : 168);
    useAll.setBounds (top.removeFromRight (146));
    top.removeFromRight (8);
    tempo.setBounds (top.removeFromRight (std::min (190, top.getWidth())));
    r.removeFromBottom (10);
    const int wide = std::clamp (getWidth() * 2 / 5, 320, listWidth);
    auto left = r.removeFromLeft (wide);
    r.removeFromLeft (12);
    details->setBounds (left.removeFromBottom (Details::height));
    left.removeFromBottom (8);
    listView.setBounds (left);
    int y = 0;
    const int w = left.getWidth() - (listView.isVerticalScrollBarShown() ? listView.getScrollBarThickness() + 2 : 0);
    for (int pass = 0; pass < 2; ++pass) // (with a scroll bar there is less room)
    {
        y = 0;
        int each = pass == 0 ? left.getWidth() : w;
        for (auto& row : rows)
        {
            const int hh = row->heightFor (each);
            row->setBounds (0, y, each, hh);
            y += hh;
        }
        addLine.setBounds (0, y, each, 30);
        addLine.setVisible (mine.lines.size() < graph::mostLines);
        list.setSize (each, y + 32);
        if (list.getHeight() <= left.getHeight())
            break;
    }
    aboutArea = r.removeFromBottom (34);
    std::vector<juce::Slider*> used;
    for (auto* s : sliders)
        if (s->isVisible())
            used.push_back (s);
    if (! used.empty())
    {
        auto line = r.removeFromBottom (30);
        const int each = line.getWidth() / static_cast<int> (used.size());
        for (auto* s : used)
            s->setBounds (line.removeFromLeft (each).withTrimmedLeft (28).withTrimmedRight (6).reduced (0, 3));
    }
    curves->setBounds (r);
}
} // namespace bb::ui
