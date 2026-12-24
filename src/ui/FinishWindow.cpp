#include "ui/FinishWindow.h"

#include "io/AudioImport.h"
#include "model/JsValue.h"
#include "ui/Theme.h"

#include <algorithm>
#include <atomic>
#include <mutex>

namespace bb::ui
{
namespace
{
const juce::Colour mint { 0xff5fd6bd };
struct Level { const char* name; double lufs; };
constexpr Level levels[] { { "Streaming, -14 LUFS: gentle, keeps the most punch", -14 }, { "Loud, -9 LUFS: like many released songs", -9 }, { "Very loud, -7.5 LUFS: for clubs, a little squashed", -7.5 } };

// what the worker and the window share (the window may be closed first)
struct Work
{
    std::atomic<bool> stop { false };
    std::atomic<double> progress { 0 };
    std::mutex lock;
    juce::String words;
};

class FinishView final : public juce::Component, private juce::Timer
{
public:
    explicit FinishView (FinishHost h) : host (std::move (h))
    {
        balance.setToggleState (true, juce::dontSendNotification);
        master.setToggleState (true, juce::dontSendNotification);
        balance.onClick = master.onClick = [this] { update(); };
        for (int i = 0; i < 3; ++i)
            loud.addItem (levels[i].name, i + 1);
        loud.setSelectedId (2, juce::dontSendNotification);
        loud.setTitle ("How loud");
        go.onClick = [this] { work != nullptr ? stop() : start(); };
        pick.setTooltip ("Choose a finished song (mp3, wav, flac...). Beatbench measures its loudness and tone; the file isn't kept.");
        pick.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("A song to sound like", juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.mp3;*.wav;*.flac;*.ogg;*.m4a;*.aac;*.wma;*.mp4;*.aif;*.aiff");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self = juce::Component::SafePointer<FinishView> (this)] (const juce::FileChooser& fc)
            {
                if (self != nullptr && fc.getResult() != juce::File())
                    self->like (fc.getResult());
            });
        };
        clearLike.onClick = [this] { likeFile = juce::File(); likeHeard = false; update(); };
        useHeard.onClick = [this] { likeHeard = true; likeFile = juce::File(); update(); };
        before.onClick = [this] { show (false); };
        after.onClick = [this] { show (true); };
        for (auto* b : { &before, &after })
            b->setTooltip ("Switches the song between how it was and how it is now, also while it plays");
        off.setTooltip ("Takes only the master's tone and loudness off again; the channels stay as they are");
        off.onClick = [this]
        {
            auto& S = host.state->project();
            host.state->commit();
            js::set (S, "finish", juce::var());
            host.state->changed();
            result = {};
            note = "The finish is off. The master is as loud as the mix itself again.";
            update();
        };
        for (auto* c : std::initializer_list<juce::Component*> { &balance, &master, &loud, &go, &pick, &clearLike, &useHeard, &before, &after, &off })
            addAndMakeVisible (c);
        go.getProperties().set ("primary", true);
        setSize (600, 600);
        update();
    }
    ~FinishView() override
    {
        if (work != nullptr)
            work->stop = true; // (nothing else: when Beatbench quits, the song is gone before this window)
    }

    void ask (const FinishAsk& a)
    {
        if (work != nullptr)
            return;
        if (a.start)
        {
            balance.setToggleState (a.balance, juce::dontSendNotification);
            master.setToggleState (a.master, juce::dontSendNotification);
        }
        for (int i = 0; i < 3 && a.lufs < 0; ++i)
            if (std::abs (levels[i].lufs - a.lufs) < .3)
                loud.setSelectedId (i + 1, juce::dontSendNotification);
        if (a.likeHeard && host.heard)
        {
            likeHeard = true;
            likeFile = juce::File();
        }
        if (a.song != juce::File())
            like (a.song);
        update();
        if (a.start)
            start();
    }
    void setHost (FinishHost h) { host = std::move (h); update(); }
    bool busy() const { return work != nullptr; }

private:
    void like (const juce::File& f)
    {
        likeFile = f;
        likeHeard = false;
        master.setToggleState (true, juce::dontSendNotification);
        update();
    }

    void start()
    {
        if (work != nullptr || host.state == nullptr || ! (balance.getToggleState() || master.getToggleState()))
            return;
        mix::Goal goal;
        goal.balance = balance.getToggleState();
        goal.master = master.getToggleState();
        goal.lufs = levels[std::clamp (loud.getSelectedId() - 1, 0, 2)].lufs;
        if (goal.master && likeHeard && host.heard)
        {
            goal.like = host.heard;
            goal.likeName = host.heardName.isNotEmpty() ? host.heardName : juce::String ("the song you played");
        }
        work = std::make_shared<Work>();
        result = {};
        note.clear();
        const auto file = goal.master ? likeFile : juce::File();
        if (file != juce::File())
            goal.likeName = file.getFileNameWithoutExtension();
        auto rp = host.renderPlugins ? host.renderPlugins (mix::renderRate) : std::pair<std::shared_ptr<const engine::PluginVoices>, std::shared_ptr<const engine::FxChains>>();
        const auto project = js::deepCopy (host.state->project());
        juce::Component::SafePointer<FinishView> self (this);
        juce::Thread::launch ([self, w = work, goal, project, file, rp, prepare = host.prepare]() mutable
        {
            mix::Result r;
            const auto say = [w] (double x, const juce::String& s)
            {
                w->progress = x;
                const std::scoped_lock g (w->lock);
                if (s.isNotEmpty())
                    w->words = s;
            };
            if (file != juce::File())
            {
                say (0, "Listening to " + goal.likeName + "...");
                io::DecodedAudio a;
                if (const auto ok = io::decodeAudioFile (file, a, 20 * 60); ok.failed())
                    r.problem = "I couldn't read that song: " + ok.getErrorMessage();
                else
                {
                    const auto s = a.channels.empty() ? mix::Sound() : mix::measure (a.channels[0], a.channels.size() > 1 ? a.channels[1] : a.channels[0], a.sampleRate, &w->stop, false);
                    if (s.valid())
                        goal.like = s;
                    else
                        r.problem = "That file is silent, so there is nothing to match.";
                }
            }
            if (r.problem.isEmpty() && ! w->stop)
            {
                say (0, "Getting ready...");
                if (prepare)
                    prepare (project);
                r = mix::finish (project, goal, rp.first, rp.second, &w->stop, say);
            }
            // (the plug-ins' copies are freed on the message thread)
            juce::MessageManager::callAsync ([self, w, r = std::move (r), project, keep = std::move (rp)]
            {
                if (self != nullptr && self->work == w)
                    self->done (r, project);
            });
        });
        startTimerHz (20);
        update();
    }
    void stop()
    {
        if (work != nullptr)
            work->stop = true;
        work = nullptr;
        stopTimer();
        note = "Stopped. Nothing was changed.";
        update();
    }
    void done (const mix::Result& r, const juce::var& listenedTo)
    {
        work = nullptr;
        stopTimer();
        auto& S = host.state->project();
        // (another song was opened meanwhile: not that one's)
        const auto ids = [] (const juce::var& P)
        {
            juce::StringArray a;
            if (auto* c = js::get (P, "channels").getArray())
                for (auto& x : *c)
                    a.add (js::get (x, "id").toString());
            return a;
        };
        const auto now = ids (S);
        const auto then = ids (listenedTo);
        if (r.problem.isNotEmpty())
            note = r.problem;
        else if (std::none_of (then.begin(), then.end(), [&now] (auto& i) { return now.contains (i); }))
            note = "Another song is open now, so I left it alone.";
        else
        {
            result = r;
            result.was = mix::current (S, r.changes);
            host.state->commit();
            mix::apply (S, r.changes);
            host.state->changed();
            isAfter = true;
        }
        update();
    }
    void show (bool wantAfter)
    {
        auto& S = host.state->project();
        if (wantAfter == isAfter)
            return update();
        if (! mix::isApplied (S, isAfter ? result.changes : result.was))
        {
            note = "The mix has changed since, so comparing would undo your changes. Ctrl+Z goes back step by step.";
            result.changes = juce::var();
            return update();
        }
        mix::apply (S, wantAfter ? result.changes : result.was);
        host.state->changed();
        isAfter = wantAfter;
        update();
    }

    void timerCallback() override { repaint(); }

    void update()
    {
        const bool busyNow = work != nullptr, have = ! result.said.isEmpty(), compare = have && js::truthy (result.changes);
        const bool likes = likeFile != juce::File() || likeHeard;
        for (auto* c : std::initializer_list<juce::Component*> { &balance, &master, &pick, &clearLike, &useHeard })
            c->setEnabled (! busyNow);
        for (auto* c : std::initializer_list<juce::Component*> { &pick, &clearLike, &useHeard })
            c->setEnabled (! busyNow && master.getToggleState());
        loud.setEnabled (! busyNow && master.getToggleState() && ! (likes && (! likeHeard || (host.heard && host.heard->valid()))));
        go.setEnabled (busyNow || balance.getToggleState() || master.getToggleState());
        go.setButtonText (busyNow ? "Stop" : have ? "Finish it again" : "Finish the song");
        clearLike.setVisible (likes);
        useHeard.setVisible (! likes && host.heard.has_value());
        before.setVisible (compare);
        after.setVisible (compare);
        before.setToggleState (compare && ! isAfter, juce::dontSendNotification);
        after.setToggleState (compare && isAfter, juce::dontSendNotification);
        off.setVisible (! busyNow && host.state != nullptr && js::truthy (js::get (js::get (host.state->project(), "finish"), "on")));
        resized();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::bg1);
        const auto draw = [&g] (juce::Rectangle<int>& r, const juce::String& x, const juce::Font& f, juce::Colour c, int gap)
        {
            juce::AttributedString a (x);
            a.setFont (f);
            a.setColour (c);
            a.setLineSpacing (2);
            juce::TextLayout l;
            l.createLayout (a, static_cast<float> (r.getWidth()));
            if (l.getHeight() > static_cast<float> (r.getHeight()) + 2)
                return;
            l.draw (g, r.toFloat());
            r.removeFromTop (juce::roundToInt (std::ceil (l.getHeight())) + gap);
        };
        const auto small = font (Face::interRegular, 12.5f), body = font (Face::interRegular, 13.5f);
        auto h = head;
        draw (h, "Finish the song", font (Face::groteskBold, 20), colours::ink, 2);
        draw (h, "Beatbench plays your song to itself, listens to every channel, and sets the mix and the master from what it hears. One undo takes it all back.", body, colours::dim, 0);
        drawCard (g, options);
        g.setFont (small);
        g.setColour (colours::dim);
        g.drawText ("Volumes, places, room, and no bass where it doesn't belong", balanceText, juce::Justification::topLeft, true);
        g.drawText ("The tone and the loudness of the whole song", masterText, juce::Justification::topLeft, true);
        g.setFont (body);
        g.setColour (master.getToggleState() ? colours::ink : colours::dim);
        g.drawText ("How loud", loudText, juce::Justification::centredLeft, true);
        g.drawText ("Sound like", likeText, juce::Justification::centredLeft, true);
        const bool likes = likeFile != juce::File() || likeHeard;
        g.setColour (likes ? mint : colours::dim);
        g.drawText (likeFile != juce::File() ? likeFile.getFileNameWithoutExtension() : likeHeard ? (host.heardName.isNotEmpty() ? host.heardName : juce::String ("the song you played")) : juce::String ("a finished song you like (optional)"), likeName,
                    juce::Justification::centredLeft, true);
        if (work != nullptr)
        {
            const double p = std::clamp (work->progress.load(), 0.0, 1.0);
            juce::String w;
            {
                const std::scoped_lock l (work->lock);
                w = work->words;
            }
            auto r = below.withHeight (60);
            g.setColour (colours::ink);
            g.setFont (body);
            g.drawText (w, r.removeFromTop (24), juce::Justification::centredLeft, true);
            auto bar = r.removeFromTop (8).toFloat();
            g.setColour (colours::bg0);
            g.fillRoundedRectangle (bar, 4);
            g.setColour (mint);
            g.fillRoundedRectangle (bar.withWidth (std::max (8.0f, bar.getWidth() * static_cast<float> (p))), 4);
            return;
        }
        auto r = below;
        if (note.isNotEmpty())
            draw (r, note, body, result.said.isEmpty() ? colours::ink : colours::sun, 10);
        if (result.said.isEmpty())
            return;
        // how loud it was and is, on a scale from -24 to -6 LUFS
        for (const bool now : { false, true })
        {
            const auto& s = now ? result.after : result.before;
            auto row = r.removeFromTop (24);
            g.setFont (font (now == isAfter ? Face::interSemiBold : Face::interRegular, 13));
            g.setColour (now == isAfter ? colours::ink : colours::dim);
            g.drawText (now ? "After" : "Before", row.removeFromLeft (54), juce::Justification::centredLeft);
            g.drawText (mix::loudnessText (s.lufs) + ", peaks " + juce::String (s.peakDb, 1) + " dB", row.removeFromRight (190), juce::Justification::centredRight);
            row.removeFromRight (10);
            auto bar = row.withSizeKeepingCentre (row.getWidth(), 8).toFloat();
            g.setColour (colours::bg0);
            g.fillRoundedRectangle (bar, 4);
            g.setColour (now ? mint : colours::dim.withAlpha (.6f));
            g.fillRoundedRectangle (bar.withWidth (std::max (8.0f, bar.getWidth() * static_cast<float> (std::clamp ((s.lufs + 24) / 18, 0.0, 1.0)))), 4);
        }
        r.removeFromTop (10);
        for (auto& l : result.said)
        {
            auto line = r;
            line.removeFromLeft (14);
            if (line.getHeight() < 18)
                break;
            g.setColour (mint);
            g.fillEllipse (static_cast<float> (r.getX()), static_cast<float> (r.getY()) + 7, 5, 5);
            draw (line, l + ".", body, colours::ink, 5);
            r = r.withTop (line.getY());
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (20, 16);
        head = r.removeFromTop (72);
        options = r.removeFromTop (196);
        auto o = options.reduced (16, 12);
        balance.setBounds (o.removeFromTop (24));
        balanceText = o.removeFromTop (22).withTrimmedLeft (28);
        master.setBounds (o.removeFromTop (24));
        masterText = o.removeFromTop (22).withTrimmedLeft (28);
        o.removeFromTop (4);
        auto l = o.removeFromTop (30);
        loudText = l.removeFromLeft (90).withTrimmedLeft (4);
        loud.setBounds (l);
        o.removeFromTop (8);
        l = o.removeFromTop (30);
        likeText = l.removeFromLeft (90).withTrimmedLeft (4);
        pick.setBounds (l.removeFromRight (110));
        l.removeFromRight (6);
        if (clearLike.isVisible())
            clearLike.setBounds (l.removeFromRight (64));
        if (useHeard.isVisible())
            useHeard.setBounds (l.removeFromRight (130));
        l.removeFromRight (6);
        likeName = l;
        r.removeFromTop (14);
        auto b = r.removeFromTop (34);
        go.setBounds (b.removeFromLeft (170));
        if (off.isVisible())
            off.setBounds (b.removeFromRight (150));
        r.removeFromTop (14);
        auto foot = r.removeFromBottom (32);
        before.setBounds (foot.removeFromLeft (130));
        foot.removeFromLeft (8);
        after.setBounds (foot.removeFromLeft (130));
        r.removeFromBottom (8);
        below = r;
    }

    FinishHost host;
    std::shared_ptr<Work> work;
    mix::Result result;
    bool isAfter = true, likeHeard = false;
    juce::File likeFile;
    juce::String note;
    juce::Rectangle<int> head, options, balanceText, masterText, loudText, likeText, likeName, below;
    juce::ToggleButton balance { "Balance the channels" }, master { "Master it" };
    juce::ComboBox loud;
    juce::TextButton go, pick { "Choose a song..." }, clearLike { "Clear" }, useHeard { "The one you played" }, before { "Hear it before" }, after { "Hear it after" }, off { "Turn the finish off" };
    std::unique_ptr<juce::FileChooser> chooser;
};

juce::Component::SafePointer<juce::DialogWindow> finishWindow;
FinishView* view() { return finishWindow != nullptr ? dynamic_cast<FinishView*> (finishWindow->getContentComponent()) : nullptr; }
} // namespace

juce::Component* showFinish (juce::Component* parent, const FinishHost& host, const FinishAsk& ask)
{
    if (finishWindow == nullptr)
    {
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (new FinishView (host));
        o.dialogTitle = "Finish the song";
        o.dialogBackgroundColour = colours::bg1;
        o.componentToCentreAround = parent;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = true;
        finishWindow = o.launchAsync();
        if (finishWindow != nullptr)
            finishWindow->setResizeLimits (520, 480, 1200, 1400);
    }
    auto* v = view();
    if (v == nullptr)
        return nullptr;
    finishWindow->toFront (true);
    if (! v->busy())
        v->setHost (host);
    v->ask (ask);
    return v;
}
bool finishBusy() { return view() != nullptr && view()->busy(); }
} // namespace bb::ui
