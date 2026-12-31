#include "ui/AiVocalWindow.h"

#include "model/Lookup.h"
#include "ui/Theme.h"

#include <algorithm>

namespace bb::ui
{
namespace
{
const juce::Colour mint { 0xff5fd6bd };
constexpr int longestText = 200;

// what was chosen last, for as long as Beatbench runs
struct Choice
{
    int singer = 2, way = 0, effect = 0;
    double speed = 1, pitch = 0, seconds = 1.2;
    int note = 57;
};
Choice& choice()
{
    static Choice c;
    return c;
}

struct Take
{
    juce::String id, name, about;
    std::optional<int> root;
    std::vector<float> shape; // how loud, for the little picture
};
std::vector<Take>& takes()
{
    static std::vector<Take> t; // newest first (message thread only)
    return t;
}

class AiVocalView final : public juce::Component, private juce::Timer
{
public:
    explicit AiVocalView (AiVocalHost h) : host (std::move (h)), list (*this)
    {
        text.setMultiLine (true);
        text.setReturnKeyStartsNewLine (false);
        text.setInputRestrictions (longestText);
        text.setFont (font (Face::interMedium, 18));
        text.setIndents (12, 10);
        text.setTextToShowWhenEmpty ("Type a word or a sentence...", colours::dim);
        text.setTitle ("The words");
        text.onReturnKey = [this] { make(); };
        text.onTextChange = [this] { update(); };
        text.onEscapeKey = [this] { if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->closeButtonPressed(); };
        for (auto& s : voice::singers())
            singer.addItem (juce::String (s.name) + ", " + s.about, singer.getNumItems() + 1);
        singer.setTitle ("Voice");
        singer.setTooltip ("None of them is a real person");
        singer.onChange = [this]
        {
            choice().singer = singer.getSelectedId() - 1;
            choice().note = voice::singers()[static_cast<size_t> (choice().singer)].note; // (where this one sings comfortably)
            note.setSelectedId (choice().note, juce::dontSendNotification);
        };
        for (auto& w : voice::ways())
        {
            auto* b = wayButtons.add (new juce::TextButton (w.name));
            const int i = wayButtons.size() - 1;
            b->setTooltip (w.about);
            b->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.4f));
            b->setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i + 1 < static_cast<int> (voice::ways().size()) ? juce::Button::ConnectedOnRight : 0));
            b->onClick = [this, i] { choice().way = i; update(); };
            addAndMakeVisible (b);
        }
        for (auto& e : voice::effects())
            effect.addItem (e.name, effect.getNumItems() + 1);
        effect.setTitle ("Effect");
        effect.onChange = [this] { choice().effect = effect.getSelectedId() - 1; update(); };
        for (int n = 36; n <= 76; ++n)
            note.addItem (model::noteNames()[static_cast<size_t> (n % 12)] + juce::String (n / 12 - 1), n);
        note.setTitle ("Note");
        note.setTooltip ("The note it is held on. In the piano roll it plays every other note from there.");
        note.onChange = [this] { choice().note = note.getSelectedId(); };
        const auto slider = [this] (juce::Slider& s, double lo, double hi, double step, double normal, const char* unit, const char* title, double Choice::* field)
        {
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 22);
            s.setRange (lo, hi, step);
            s.setTextValueSuffix (unit);
            s.setDoubleClickReturnValue (true, normal);
            s.setTitle (title);
            s.onValueChange = [&s, field] { choice().*field = s.getValue(); };
            addAndMakeVisible (s);
        };
        slider (speed, .5, 2, .05, 1, " x", "Speed", &Choice::speed);
        slider (pitch, -12, 12, 1, 0, " st", "Pitch", &Choice::pitch);
        slider (seconds, .4, 5, .1, 1.2, " s", "Length", &Choice::seconds);
        go.getProperties().set ("primary", true);
        go.onClick = [this] { make(); };
        get.getProperties().set ("primary", true);
        get.onClick = [this] { home->downloading() ? home->stopDownload() : home->download(); update(); };
        away.setTooltip ("Frees about 101 MB. The vocals you made stay, and the voices can be downloaded again.");
        away.onClick = [this]
        {
            if (! std::exchange (sure, true))
                return update();
            const auto r = home->voices.remove();
            sure = false;
            note1 = r.failed() ? r.getErrorMessage() : juce::String();
            update();
        };
        away.onStateChange = [this] { if (sure && ! away.isOver()) { sure = false; away.setButtonText ("Delete the voices"); } };
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        for (auto* c : std::initializer_list<juce::Component*> { &text, &singer, &effect, &note, &go, &get, &away, &view })
            addAndMakeVisible (c);
        setSize (640, 660);
        show();
        startTimerHz (15);
    }

    void setHost (AiVocalHost h) { host = std::move (h); }
    bool busy() const { return making > 0; }
    void ask (const AiVocalAsk& a)
    {
        if (a.text.isNotEmpty())
            text.setText (a.text.substring (0, longestText), juce::dontSendNotification);
        text.moveCaretToEnd();
        if (a.singer >= 0)
        {
            choice().singer = std::min (a.singer, static_cast<int> (voice::singers().size()) - 1);
            choice().note = voice::singers()[static_cast<size_t> (choice().singer)].note;
        }
        if (a.way >= 0)
            choice().way = std::min (a.way, 2);
        if (a.effect >= 0)
            choice().effect = std::min (a.effect, static_cast<int> (voice::effects().size()) - 1);
        show();
        if (a.start)
        {
            if (home->voices.installed())
                make (a.use);
            else
                (a.use ? waitingToUse : waiting) = true; // (as soon as the voices are here)
        }
        text.grabKeyboardFocus();
    }

private:
    // the takes, one row each
    class List final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit List (AiVocalView& v) : owner (v) {}
        static constexpr int row = 52;
        enum class Part { none, play, use, remove };
        juce::Rectangle<int> area (int i, Part p) const
        {
            auto r = juce::Rectangle<int> (0, i * row, getWidth(), row - 6).reduced (8, 0);
            const auto del = r.removeFromRight (30), use = r.removeFromRight (118);
            return p == Part::remove ? del.withSizeKeepingCentre (26, 26) : p == Part::use ? use.withSizeKeepingCentre (110, 28) : p == Part::play ? r.removeFromLeft (34).withSizeKeepingCentre (30, 30) : r.withTrimmedLeft (44).withTrimmedRight (8);
        }
        std::pair<int, Part> at (juce::Point<int> m) const
        {
            const int i = m.y / row;
            if (i < 0 || i >= static_cast<int> (takes().size()) || m.y % row >= row - 6)
                return { -1, Part::none };
            for (const auto p : { Part::use, Part::remove })
                if (area (i, p).contains (m))
                    return { i, p };
            return { i, Part::play }; // (anywhere else on the row plays it)
        }
        void paint (juce::Graphics& g) override
        {
            for (int i = 0; i < static_cast<int> (takes().size()); ++i)
            {
                const auto& t = takes()[static_cast<size_t> (i)];
                const bool now = owner.playing == t.id;
                const auto card = juce::Rectangle<int> (0, i * row, getWidth(), row - 6).toFloat();
                g.setColour (over.first == i ? juce::Colour (0xff2b313b) : juce::Colour (0xff242932));
                g.fillRoundedRectangle (card, 8);
                const auto b = area (i, Part::play).toFloat();
                g.setColour (mint.withAlpha (over.first == i && over.second == Part::play ? .45f : .28f));
                g.fillEllipse (b);
                g.setColour (mint.brighter (.3f));
                juce::Path p;
                if (now)
                    p.addRectangle (b.withSizeKeepingCentre (10, 10));
                else
                    p.addTriangle (b.getCentreX() - 4, b.getCentreY() - 6, b.getCentreX() - 4, b.getCentreY() + 6, b.getCentreX() + 7, b.getCentreY());
                g.fillPath (p);
                auto words = area (i, Part::none);
                const auto picture = words.removeFromRight (110).withSizeKeepingCentre (100, 28).toFloat();
                g.setColour (now ? mint : colours::dim.withAlpha (.7f));
                const float step = picture.getWidth() / static_cast<float> (std::max<size_t> (1, t.shape.size()));
                for (size_t k = 0; k < t.shape.size(); ++k)
                    g.fillRect (picture.getX() + static_cast<float> (k) * step, picture.getCentreY() - t.shape[k] * 14, std::max (1.0f, step - 1), std::max (1.0f, t.shape[k] * 28));
                g.setColour (colours::ink);
                g.setFont (font (Face::interSemiBold, 14));
                g.drawText (t.name, words.removeFromTop (27).withTrimmedTop (5), juce::Justification::centredLeft, true);
                g.setColour (colours::dim);
                g.setFont (font (Face::interRegular, 12));
                g.drawText (t.about, words.withTrimmedBottom (4), juce::Justification::centredLeft, true);
                const auto u = area (i, Part::use).toFloat();
                g.setColour (over.first == i && over.second == Part::use ? juce::Colour (0xff3d4552) : juce::Colour (0xff333a45));
                g.fillRoundedRectangle (u, 7);
                g.setColour (colours::ink);
                g.setFont (font (Face::interMedium, 12.5f));
                g.drawText ("Add to the beat", u, juce::Justification::centred, false);
                const auto x = area (i, Part::remove).toFloat().withSizeKeepingCentre (9, 9);
                g.setColour (over.first == i && over.second == Part::remove ? colours::coral : colours::dim);
                g.drawLine ({ x.getTopLeft(), x.getBottomRight() }, 1.6f);
                g.drawLine ({ x.getTopRight(), x.getBottomLeft() }, 1.6f);
            }
        }
        void mouseMove (const juce::MouseEvent& e) override
        {
            const auto now = at (e.getPosition());
            if (now == over)
                return;
            over = now;
            setTooltip (over.second == Part::use ? "Puts it on the channel rack as its own channel" : over.second == Part::remove ? "Takes it out of My sounds" : over.second == Part::play ? "Click to hear it" : "");
            setMouseCursor (over.first >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
        void mouseExit (const juce::MouseEvent&) override { over = { -1, Part::none }; repaint(); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            const auto [i, p] = at (e.getPosition());
            if (i < 0 || ! e.mouseWasClicked())
                return;
            const auto t = takes()[static_cast<size_t> (i)];
            if (p == Part::use && owner.host.use)
                owner.host.use (t.id, t.root);
            else if (p == Part::remove)
            {
                if (owner.playing == t.id)
                    owner.hush();
                takes().erase (takes().begin() + i);
                if (owner.host.remove)
                    owner.host.remove (t.id);
                owner.note1 = "\"" + t.name + "\" is out of My sounds.";
                over = { -1, Part::none };
                owner.update();
            }
            else if (owner.playing == t.id)
                owner.hush();
            else
                owner.hear (t.id);
        }

    private:
        AiVocalView& owner;
        std::pair<int, Part> over { -1, Part::none };
    };

    void hear (const juce::String& id)
    {
        if (host.play)
            host.play (id);
        playing = id;
        list.repaint();
    }
    void hush()
    {
        if (host.stop)
            host.stop();
        playing.clear();
        list.repaint();
    }

    void make (bool use = false)
    {
        if (text.getText().trim().isEmpty() || ! home->voices.installed())
            return update();
        const auto& c = choice();
        voice::Ask a;
        a.text = text.getText().trim();
        a.singer = c.singer;
        a.way = static_cast<voice::Way> (c.way);
        a.effect = static_cast<voice::Effect> (c.effect);
        a.speed = c.speed;
        a.pitch = c.pitch;
        a.note = c.note;
        a.seconds = c.seconds;
        if (host.song)
            host.song (a);
        ++making;
        note1.clear();
        home->make (a, [self = juce::Component::SafePointer<AiVocalView> (this), keep = host.keep, use] (const voice::Made& m) { done (self.getComponent(), keep, use, m); });
        update();
    }
    // (also when the window was closed meanwhile: it still lands in My sounds)
    static void done (AiVocalView* self, const std::function<juce::String (const voice::Made&)>& keep, bool use, const voice::Made& m)
    {
        Take t;
        if (m.problem.isEmpty() && keep)
        {
            t.id = keep (m);
            t.name = m.name;
            const auto& who = voice::singers()[static_cast<size_t> (m.ask.singer)];
            t.about = who.name;
            if (m.ask.way != voice::Way::spoken)
                t.about << ", " << juce::String (voice::ways()[static_cast<size_t> (m.ask.way)].name).toLowerCase();
            if (m.root)
                t.about << " (" << model::noteNames()[static_cast<size_t> (*m.root % 12)] << *m.root / 12 - 1 << ")";
            if (m.ask.effect != voice::Effect::none)
                t.about << ", " << juce::String (voice::effects()[static_cast<size_t> (m.ask.effect)].name).toLowerCase();
            t.root = m.root;
            const auto& x = m.channels.front();
            constexpr size_t bars = 34;
            float top = 1e-6f;
            for (size_t k = 0; k < bars; ++k)
            {
                float p = 0;
                for (size_t i = x.size() * k / bars; i < x.size() * (k + 1) / bars; ++i)
                    p = std::max (p, std::abs (x[i]));
                t.shape.push_back (p);
                top = std::max (top, p);
            }
            for (auto& p : t.shape)
                p /= top;
            std::erase_if (takes(), [&t] (auto& o) { return o.id == t.id; }); // (the very same one again)
            takes().insert (takes().begin(), t);
            if (takes().size() > 60)
                takes().pop_back();
        }
        if (self == nullptr)
            return;
        self->making = std::max (0, self->making - 1);
        if (m.problem.isNotEmpty())
            self->note1 = m.problem;
        else
        {
            self->note1 = "\"" + t.name + "\" is in My sounds, under AI vocals.";
            if (! m.guessed.isEmpty())
                self->note1 << " I guessed how to say " << m.guessed.joinIntoString (", ") << ": if it's wrong, spell it the way it sounds.";
            self->hear (t.id);
            if (use && self->host.use)
                self->host.use (t.id, t.root);
        }
        self->update();
    }

    void show()
    {
        const auto& c = choice();
        singer.setSelectedId (c.singer + 1, juce::dontSendNotification);
        effect.setSelectedId (c.effect + 1, juce::dontSendNotification);
        note.setSelectedId (c.note, juce::dontSendNotification);
        speed.setValue (c.speed, juce::dontSendNotification);
        pitch.setValue (c.pitch, juce::dontSendNotification);
        seconds.setValue (c.seconds, juce::dontSendNotification);
        update();
    }

    void timerCallback() override
    {
        if (playing.isNotEmpty() && host.isPlaying && ! host.isPlaying())
        {
            playing.clear();
            list.repaint();
        }
        const bool here = home->voices.installed() && ! home->downloading();
        if (home->downloading() || here != wasHere)
            update();
        if (here && (waiting || waitingToUse))
        {
            const bool use = std::exchange (waitingToUse, false);
            waiting = false;
            make (use);
        }
    }

    void update()
    {
        wasHere = home->voices.installed() && ! home->downloading();
        for (int i = 0; i < wayButtons.size(); ++i)
            wayButtons[i]->setToggleState (i == choice().way, juce::dontSendNotification);
        const bool held = choice().way == static_cast<int> (voice::Way::note);
        note.setVisible (held);
        seconds.setVisible (held);
        get.setVisible (! wasHere);
        get.setButtonText (home->downloading() ? "Stop" : "Download the voices (" + juce::String (juce::roundToInt (static_cast<double> (voice::Voices::downloadBytes()) / 1e6)) + " MB)");
        view.setVisible (wasHere);
        go.setEnabled (wasHere && text.getText().trim().isNotEmpty());
        away.setVisible (wasHere);
        away.setEnabled (making == 0);
        away.setButtonText (sure ? "Click again to delete" : "Delete the voices");
        go.setButtonText (making > 0 ? "Making it..." : "Make it");
        effect.setTooltip (voice::effects()[static_cast<size_t> (choice().effect)].about);
        resized();
        repaint();
        list.repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::bg1);
        const auto body = font (Face::interRegular, 13.5f), label = font (Face::interMedium, 12.5f);
        const auto draw = [&g, &body] (juce::Rectangle<int> r, const juce::String& s, juce::Colour c)
        {
            juce::AttributedString a (s);
            a.setFont (body);
            a.setColour (c);
            a.setLineSpacing (2);
            a.draw (g, r.toFloat());
        };
        g.setColour (colours::ink);
        g.setFont (font (Face::groteskBold, 20));
        g.drawText ("AI vocals", head.withHeight (26), juce::Justification::centredLeft, false);
        draw (head.withTrimmedTop (28), "Type something and a voice says or sings it, on this computer. Each one lands in My sounds, ready for your beat.", colours::dim);
        drawCard (g, options);
        g.setFont (label);
        g.setColour (colours::dim);
        for (auto& [r, s] : labels)
            g.drawText (s, r, juce::Justification::centredLeft, false);
        if (wasHere)
        {
            draw (status, note1.isNotEmpty() ? note1 : juce::String ("Press Enter to make it."), note1.isNotEmpty() ? colours::ink : colours::dim);
            if (takes().empty())
            {
                g.setColour (colours::dim);
                g.setFont (body);
                g.drawText ("What you make shows up here.", view.getBounds(), juce::Justification::centred, false);
            }
            return;
        }
        auto r = below;
        if (home->downloading())
        {
            g.setColour (colours::ink);
            g.setFont (body);
            g.drawText (home->doing() + "... " + juce::String (juce::roundToInt (home->progress() * 100)) + "%" + (waiting || waitingToUse ? "  Your words are made as soon as it's done." : ""), r.removeFromTop (24), juce::Justification::centredLeft, true);
            const auto bar = r.removeFromTop (8).toFloat();
            g.setColour (colours::bg0);
            g.fillRoundedRectangle (bar, 4);
            g.setColour (mint);
            g.fillRoundedRectangle (bar.withWidth (std::max (8.0f, bar.getWidth() * static_cast<float> (std::clamp (home->progress(), 0.0, 1.0)))), 4);
            return;
        }
        const auto wrong = home->problem();
        draw (r.withHeight (64), wrong.isNotEmpty() && wrong != "Stopped." ? wrong : juce::String ("The voices are downloaded once. They run on your computer, so nothing you type is sent anywhere. The voices speak English, none of them is a real person, and what you make is free to use in your music."),
              wrong.isNotEmpty() && wrong != "Stopped." ? colours::sun : colours::ink);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (20, 16);
        head = r.removeFromTop (68);
        away.setBounds (head.getRight() - 150, head.getY(), 150, 24);
        text.setBounds (r.removeFromTop (68));
        r.removeFromTop (12);
        const bool held = note.isVisible();
        options = r.removeFromTop (held ? 164 : 126);
        auto o = options.reduced (14, 10);
        labels.clear();
        const auto row = [&o]
        {
            const auto l = o.removeFromTop (30);
            o.removeFromTop (8);
            return l;
        };
        const auto named = [this] (juce::Rectangle<int>& l, const char* s, int w) { labels.emplace_back (l.removeFromLeft (w), s); };
        auto l = row();
        named (l, "Voice", 58);
        singer.setBounds (l);
        l = row();
        named (l, "Style", 58);
        auto e = l.removeFromRight (std::max (170, l.getWidth() / 3));
        named (e, "Effect", 50);
        effect.setBounds (e);
        l.removeFromRight (14);
        for (int i = 0; i < wayButtons.size(); ++i)
            wayButtons[i]->setBounds (l.removeFromLeft (l.getWidth() / (wayButtons.size() - i)));
        l = row();
        auto half = l.removeFromLeft (l.getWidth() / 2 - 7);
        named (half, "Speed", 58);
        speed.setBounds (half);
        l.removeFromLeft (14);
        named (l, "Pitch", 50);
        pitch.setBounds (l);
        if (held)
        {
            l = row();
            half = l.removeFromLeft (l.getWidth() / 2 - 7);
            named (half, "Note", 58);
            note.setBounds (half.removeFromLeft (100));
            l.removeFromLeft (14);
            named (l, "Length", 50);
            seconds.setBounds (l);
        }
        r.removeFromTop (12);
        if (! wasHere)
        {
            go.setBounds ({});
            get.setBounds (r.removeFromTop (36).withWidth (250));
            r.removeFromTop (12);
            below = r;
            return;
        }
        auto b = r.removeFromTop (36);
        go.setBounds (b.removeFromLeft (130));
        b.removeFromLeft (12);
        status = b;
        r.removeFromTop (12);
        view.setBounds (r);
        list.setSize (r.getWidth() - (static_cast<int> (takes().size()) * List::row > r.getHeight() ? 12 : 0), std::max (1, static_cast<int> (takes().size()) * List::row));
    }

    AiVocalHost host;
    juce::SharedResourcePointer<voice::VoicesHome> home;
    juce::TextEditor text;
    juce::ComboBox singer, effect, note;
    juce::OwnedArray<juce::TextButton> wayButtons;
    juce::Slider speed, pitch, seconds;
    juce::TextButton go { "Make it" }, get, away;
    List list;
    juce::Viewport view;
    juce::Rectangle<int> head, options, status, below;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> labels;
    juce::String note1, playing;
    int making = 0;
    bool sure = false, wasHere = false, waiting = false, waitingToUse = false;
};

juce::Component::SafePointer<juce::DialogWindow> aiWindow;
AiVocalView* view() { return aiWindow != nullptr ? dynamic_cast<AiVocalView*> (aiWindow->getContentComponent()) : nullptr; }
} // namespace

juce::Component* showAiVocal (juce::Component* parent, const AiVocalHost& host, const AiVocalAsk& ask)
{
    if (aiWindow == nullptr)
    {
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (new AiVocalView (host));
        o.dialogTitle = "AI vocals";
        o.dialogBackgroundColour = colours::bg1;
        o.componentToCentreAround = parent;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = true;
        aiWindow = o.launchAsync();
        if (aiWindow != nullptr)
            aiWindow->setResizeLimits (560, 520, 1200, 1400);
    }
    auto* v = view();
    if (v == nullptr)
        return nullptr;
    aiWindow->toFront (true);
    v->setHost (host);
    v->ask (ask);
    return v;
}
bool aiVocalBusy() { return view() != nullptr && view()->busy(); }
} // namespace bb::ui
