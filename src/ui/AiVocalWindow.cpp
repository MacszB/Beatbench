#include "ui/AiVocalWindow.h"

#include "model/Lookup.h"
#include "ui/Theme.h"
#include "vocals/OtherLanguages.h"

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
    int singer = 2, way = static_cast<int> (voice::Way::song), effect = 0, take = 0;
    juce::String language; // empty: found out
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
            chip (singerButtons, s.name, juce::String (s.name) + ": " + s.about + ". Click to hear it.", [this] (int i)
            {
                choice().singer = i;
                choice().note = voice::singers()[static_cast<size_t> (i)].note; // (where this one sings comfortably)
                note.setSelectedId (choice().note, juce::dontSendNotification);
            });
        for (auto& w : voice::ways())
            chip (wayButtons, w.name, juce::String (w.about) + ". Click to hear it.", [] (int i) { choice().way = i; });
        for (auto& e : voice::effects())
            chip (effectButtons, e.name, juce::String (e.about) + ". Click to hear it.", [] (int i) { choice().effect = i; });
        // (the one that listens to the song comes first)
        wayButtons.move (static_cast<int> (voice::Way::song), 0);
        other.setTooltip ("The same words with another rhythm and melody. Says what you typed, or the test sentence. Make it keeps the one you heard last.");
        other.onClick = [this]
        {
            ++choice().take;
            preview (text.getText().trim());
        };
        language.addItem ("Automatic", 1);
        for (size_t i = 0; i < voice::languages().size(); ++i)
            language.addItem (voice::languages()[i].name, static_cast<int> (i) + 2);
        language.setTitle ("Language");
        language.setTooltip ("What your words are read as. The voices are English, so other languages have an accent.");
        language.setSelectedId (1, juce::dontSendNotification);
        for (size_t i = 0; i < voice::languages().size(); ++i)
            if (choice().language == voice::languages()[i].id)
                language.setSelectedId (static_cast<int> (i) + 2, juce::dontSendNotification);
        language.onChange = [this]
        {
            const int i = language.getSelectedId() - 2;
            choice().language = i >= 0 ? voice::languages()[static_cast<size_t> (i)].id : "";
        };
        again.setTooltip ("Hear these settings again. Previews aren't kept in My sounds.");
        again.onClick = [this] { playing == previewId ? hush() : preview(); };
        for (int n = 36; n <= 76; ++n)
            note.addItem (model::noteNames()[static_cast<size_t> (n % 12)] + juce::String (n / 12 - 1), n);
        note.setTitle ("Note");
        note.setTooltip ("The note it is held on. In the piano roll it plays every other note from there.");
        note.onChange = [this] { choice().note = note.getSelectedId(); preview(); };
        const auto slider = [this] (juce::Slider& s, double lo, double hi, double step, double normal, const char* unit, const char* title, double Choice::* field)
        {
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 22);
            s.setRange (lo, hi, step);
            s.setTextValueSuffix (unit);
            s.setDoubleClickReturnValue (true, normal);
            s.setTitle (title);
            s.onValueChange = [this, &s, field] { choice().*field = s.getValue(); soon = juce::Time::getMillisecondCounter() + 350; }; // (heard once it is let go)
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
        for (auto* c : std::initializer_list<juce::Component*> { &text, &language, &again, &other, &note, &go, &get, &away, &view })
            addAndMakeVisible (c);
        setSize (720, 680);
        show();
        startTimerHz (15);
    }

    void setHost (AiVocalHost h) { host = std::move (h); }
    bool busy() const { return making > 0 || wanted.isNotEmpty() || soon != 0; }
    void slide (double to, double tone)
    {
        speed.setValue (to, juce::sendNotificationSync);
        pitch.setValue (tone, juce::sendNotificationSync);
    }
    void pick (int s, int w, int e)
    {
        for (auto [group, i] : { std::pair { &singerButtons, s }, { &wayButtons, w < 0 ? -1 : wayPlace (w) }, { &effectButtons, e } })
            if (i >= 0 && i < group->size())
                (*group)[i]->onClick();
    }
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
            choice().way = std::min (a.way, static_cast<int> (voice::ways().size()) - 1);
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
        update();
    }

    // one choice: click it to choose and hear it, click it again to stop or hear it once more
    void chip (juce::OwnedArray<juce::TextButton>& group, const juce::String& name, const juce::String& about, std::function<void (int)> choose)
    {
        auto* b = group.add (new juce::TextButton (name));
        b->setTooltip (about);
        b->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.4f));
        b->onClick = [this, b, i = group.size() - 1, choose = std::move (choose)]
        {
            if (b->getToggleState() && playing == previewId)
                return hush();
            if (! b->getToggleState())
                choose (i);
            preview();
        };
        addAndMakeVisible (b);
    }

    // where a style's button is
    static int wayPlace (int way) { return way == static_cast<int> (voice::Way::song) ? 0 : way + 1; }

    // the default sentence (or these words) with the settings as they are
    void preview (const juce::String& words = {})
    {
        soon = 0;
        if (! home->voices.installed() || home->downloading())
            return update();
        auto a = settings (words.isNotEmpty() ? words : juce::String (voice::sampleWords));
        if (words.isEmpty())
            a.language = "en";
        // what makes a difference to the sound
        juce::String key;
        key << a.singer << " " << static_cast<int> (a.way) << " " << static_cast<int> (a.effect) << " " << a.speed << " " << a.pitch;
        if (a.way == voice::Way::note)
            key << " n" << a.note << " " << a.seconds;
        if (a.way == voice::Way::tune || a.effect == voice::Effect::harmony)
            key << " k" << a.key << (a.minor ? "m" : "");
        if (a.effect == voice::Effect::stutter)
            key << " b" << a.bpm;
        if (a.way == voice::Way::song)
        {
            key << " s" << a.bpm << " " << a.key << (a.minor ? "m " : " ") << a.take << " " << a.feel.swing << " " << a.feel.energy << " " << a.feel.melodic << (a.feel.halfTime ? "h" : "");
            for (const double n : a.feel.notes)
                key << " " << n;
        }
        if (words.isNotEmpty())
            key << " " << a.language << ":" << words;
        if (playing.isNotEmpty())
            hush();
        for (auto& [k, m] : previews())
            if (k == key)
            {
                wanted.clear();
                hearPreview (*m);
                return update();
            }
        wanted = key;
        home->preview (a, [self = juce::Component::SafePointer<AiVocalView> (this), key] (const voice::Made& m)
        {
            if (m.problem.isEmpty())
            {
                previews().emplace_back (key, std::make_shared<const voice::Made> (m));
                if (previews().size() > 40)
                    previews().erase (previews().begin());
            }
            if (self == nullptr || self->wanted != key) // (something else was chosen meanwhile)
                return;
            self->wanted.clear();
            if (m.problem.isNotEmpty())
                self->note1 = m.problem;
            else
                self->hearPreview (m);
            self->update();
        });
        update();
    }
    void hearPreview (const voice::Made& m)
    {
        if (host.hear)
            host.hear (m);
        playing = previewId;
    }
    static std::vector<std::pair<juce::String, std::shared_ptr<const voice::Made>>>& previews()
    {
        static std::vector<std::pair<juce::String, std::shared_ptr<const voice::Made>>> p;
        return p;
    }

    voice::Ask settings (const juce::String& words) const
    {
        const auto& c = choice();
        voice::Ask a;
        a.text = words;
        a.singer = c.singer;
        a.way = static_cast<voice::Way> (c.way);
        a.effect = static_cast<voice::Effect> (c.effect);
        a.speed = c.speed;
        a.pitch = c.pitch;
        a.note = c.note;
        a.seconds = c.seconds;
        a.language = c.language;
        a.take = c.take;
        if (host.song)
            host.song (a);
        song = a.feel.heard ? "Your song: " + a.feel.about : juce::String ("Your song is empty, so this follows a plain ") + juce::String (juce::roundToInt (a.bpm)) + " BPM beat";
        return a;
    }

    void make (bool use = false)
    {
        if (text.getText().trim().isEmpty() || ! home->voices.installed())
            return update();
        const auto a = settings (text.getText().trim());
        wanted.clear(); // (a preview on its way isn't heard over it)
        soon = 0;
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
            if (m.ask.way == voice::Way::song)
                t.about << ", to your song: " << length (m);
            else if (m.ask.way != voice::Way::spoken)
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
            if (m.ask.way == voice::Way::song)
                self->note1 << " It is " << length (m) << " long at " << juce::roundToInt (m.ask.bpm) << " BPM: put it on the first step of a bar.";
            for (auto& l : voice::languages())
                if (m.language == l.id && m.language != "en" && m.ask.language.isEmpty())
                    self->note1 << " Read as " << (m.language == "xx" ? "another language" : l.name) << ".";
            if (! m.guessed.isEmpty())
                self->note1 << " I guessed how to say " << m.guessed.joinIntoString (", ") << ": if it's wrong, spell it the way it sounds.";
            self->hear (t.id);
            if (use && self->host.use)
                self->host.use (t.id, t.root);
        }
        self->update();
    }

    // "a bar and a half"
    static juce::String length (const voice::Made& m)
    {
        const double b = std::ceil (m.plan.bars (m.ask.bpm) * 4 - .15) / 4;
        return b <= .25 ? "a beat" : b < 1 ? juce::String (juce::roundToInt (b * 4)) + " beats" : juce::String (b) + (juce::approximatelyEqual (b, 1.0) ? " bar" : " bars");
    }

    void show()
    {
        const auto& c = choice();
        settings ({}); // (what the song is like now)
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
            update();
        }
        if (soon != 0 && juce::Time::getMillisecondCounter() >= soon && ! speed.isMouseButtonDown (true) && ! pitch.isMouseButtonDown (true) && ! seconds.isMouseButtonDown (true))
            preview();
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
        for (auto [list_, on] : { std::pair { &singerButtons, choice().singer }, { &wayButtons, wayPlace (choice().way) }, { &effectButtons, choice().effect } })
            for (int i = 0; i < list_->size(); ++i)
                (*list_)[i]->setToggleState (i == on, juce::dontSendNotification);
        again.setVisible (wasHere);
        again.setButtonText (playing == previewId ? "Stop" : "Preview");
        const bool held = choice().way == static_cast<int> (voice::Way::note);
        note.setVisible (held);
        seconds.setVisible (held);
        other.setVisible (choice().way == static_cast<int> (voice::Way::song));
        other.setEnabled (wasHere);
        get.setVisible (! wasHere);
        get.setButtonText (home->downloading() ? "Stop" : "Download the voices (" + juce::String (juce::roundToInt (static_cast<double> (voice::Voices::downloadBytes()) / 1e6)) + " MB)");
        view.setVisible (wasHere);
        go.setEnabled (wasHere && text.getText().trim().isNotEmpty());
        away.setVisible (wasHere);
        away.setEnabled (! busy());
        away.setButtonText (sure ? "Click again to delete" : "Delete the voices");
        go.setButtonText (making > 0 ? "Making it..." : "Make it");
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
        const auto& who = voice::singers()[static_cast<size_t> (choice().singer)];
        g.setFont (body);
        g.setColour (colours::ink);
        g.drawText (! wasHere ? juce::String (who.name) + ", " + who.about + ". Once the voices are here, everything below plays when you click it."
                              : (wanted.isNotEmpty() ? "Getting it ready: " : juce::String()) + who.name + ", " + who.about + ". Click anything below to hear \"" + voice::sampleWords + "\"",
                    hint, juce::Justification::centredLeft, true);
        g.setFont (label);
        g.setColour (colours::dim);
        for (auto& [r, s] : labels)
            g.drawText (s, r, juce::Justification::centredLeft, true);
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
        draw (r.withHeight (64), wrong.isNotEmpty() && wrong != "Stopped." ? wrong : juce::String ("The voices are downloaded once. They run on your computer, so nothing you type is sent anywhere. They speak English, and other languages with an accent. None of them is a real person, and what you make is free to use in your music."),
              wrong.isNotEmpty() && wrong != "Stopped." ? colours::sun : colours::ink);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (20, 16);
        head = r.removeFromTop (54);
        away.setBounds (head.getRight() - 150, head.getY(), 150, 24);
        auto top = r.removeFromTop (60);
        auto side = top.removeFromRight (170);
        text.setBounds (top.withTrimmedRight (10));
        labels.clear();
        labels.emplace_back (side.removeFromTop (24), "Language");
        language.setBounds (side.removeFromTop (28));
        r.removeFromTop (10);
        const bool held = note.isVisible(), performed = other.isVisible();
        options = r.removeFromTop (held || performed ? 240 : 208);
        auto o = options.reduced (14, 10);
        const auto row = [&o]
        {
            const auto l = o.removeFromTop (28);
            o.removeFromTop (4);
            return l;
        };
        const auto named = [this] (juce::Rectangle<int>& l, const juce::String& s, int w) { labels.emplace_back (l.removeFromLeft (w), s); };
        auto l = row();
        again.setBounds (l.removeFromRight (90).withTrimmedBottom (2));
        l.removeFromRight (8);
        hint = l;
        const auto fill = [] (juce::Rectangle<int> l2, const juce::OwnedArray<juce::TextButton>& list_, int from, int to, int columns)
        {
            const float w = static_cast<float> (l2.getWidth() + 4) / static_cast<float> (columns);
            for (int i = from; i < to; ++i)
            {
                const int x = juce::roundToInt (w * static_cast<float> (i - from)), x2 = juce::roundToInt (w * static_cast<float> (i - from + 1));
                list_[i]->setBounds (l2.getX() + x, l2.getY(), x2 - x - 4, l2.getHeight());
            }
        };
        const auto& all = voice::singers();
        const int women = static_cast<int> (std::count_if (all.begin(), all.end(), [] (auto& s) { return ! s.man(); })); // (they come first)
        l = row();
        named (l, "Women", 58);
        fill (l, singerButtons, 0, women, women);
        l = row();
        named (l, "Men", 58);
        fill (l, singerButtons, women, singerButtons.size(), women);
        l = row();
        named (l, "Style", 58);
        fill (l, wayButtons, 0, wayButtons.size(), 4);
        l = row();
        named (l, "Effect", 58);
        // (each as wide as its word: "Whisper" and "Harmony" were cut short)
        std::vector<int> wide;
        int words = 0;
        for (auto* b : effectButtons)
        {
            wide.push_back (static_cast<int> (std::ceil (juce::GlyphArrangement::getStringWidth (getLookAndFeel().getTextButtonFont (*b, l.getHeight()), b->getButtonText()))));
            words += wide.back() + 4;
        }
        const int air = std::max (0, l.getWidth() + 4 - words) / std::max (1, effectButtons.size());
        for (int i = 0; i < effectButtons.size(); ++i)
        {
            effectButtons[i]->setBounds (l.removeFromLeft (wide[static_cast<size_t> (i)] + air));
            l.removeFromLeft (4);
        }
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
        if (performed)
        {
            l = row();
            other.setBounds (l.removeFromRight (120));
            named (l, song, l.getWidth() - 8);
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
    juce::ComboBox note, language;
    juce::OwnedArray<juce::TextButton> singerButtons, wayButtons, effectButtons;
    juce::Slider speed, pitch, seconds;
    juce::TextButton go { "Make it" }, get, away, again, other { "Another take" };
    List list;
    juce::Viewport view;
    juce::Rectangle<int> head, options, hint, status, below;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> labels;
    inline static const juce::String previewId { "preview" };
    mutable juce::String song; // what it is like
    juce::String note1, playing; // the vocal heard now: its id, or the preview's
    juce::String wanted;         // the preview being made
    juce::uint32 soon = 0;       // when to preview what a slider was moved to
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
            aiWindow->setResizeLimits (720, 540, 1200, 1400);
    }
    auto* v = view();
    if (v == nullptr)
        return nullptr;
    aiWindow->toFront (true);
    v->setHost (host);
    v->ask (ask);
    return v;
}
void aiVocalPick (int singer, int way, int effect)
{
    if (auto* v = view())
        v->pick (singer, way, effect);
}
void aiVocalSlide (double speed, double pitch)
{
    if (auto* v = view())
        v->slide (speed, pitch);
}
bool aiVocalBusy() { return view() != nullptr && view()->busy(); }
} // namespace bb::ui
