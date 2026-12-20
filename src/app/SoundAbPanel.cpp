#include "app/SoundAbPanel.h"

#include "engine/RenderOne.h"
#include "model/SoundCatalog.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace bb
{
namespace
{
const juce::Colour bg2 { 0xff242932 }, line { 0xff353c48 }, ink { 0xffdfe3ea }, dim { 0xff929bad }, mint { 0xff5fd6bd }, coral { 0xffff7a85 };

// The repository this build came from: the first folder above the program with reference/beatbench-web.
juce::File findRepo()
{
    auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    for (int i = 0; i < 8 && dir.exists(); ++i, dir = dir.getParentDirectory())
        if (dir.getChildFile ("reference/beatbench-web").isDirectory())
            return dir;
    return {};
}
} // namespace

SoundAbPanel::SoundAbPanel (AudioEngine& e) : engine (e)
{
    repo = findRepo();
    renders = repo.getChildFile ("reference/renders/all-44100");

    const auto doc = juce::JSON::parse (repo.getChildFile ("tests/fixtures/sounds/deliberate-differences.json"));
    if (auto* o = doc["sounds"].getDynamicObject())
        for (auto& p : o->getProperties())
            deliberate[p.name.toString()] = p.value.toString();

    for (const auto& s : model::SoundCatalog::builtIn().all())
        all.push_back ({ s.id, s.name, s.cat, deliberate.count (s.id) != 0 });

    title.setText ("Sound A/B (debug): browser render vs Beatbench", juce::dontSendNotification);
    title.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    title.setColour (juce::Label::textColourId, ink);
    info.setColour (juce::Label::textColourId, dim);
    info.setJustificationType (juce::Justification::topLeft);
    info.setText (renders.isDirectory() ? "Click a sound (or move with the arrow keys): it plays the browser's version, a short pause, then Beatbench's."
                                        : "No browser renders found (reference/renders/all-44100): run tools/render-reference.html?set=all&seed=1 first. Native still plays.",
                  juce::dontSendNotification);
    filter.setTextToShowWhenEmpty ("Search sounds", dim);
    filter.onTextChange = [this] { applyFilter(); };
    onlyDeliberate.setColour (juce::ToggleButton::textColourId, ink);
    onlyDeliberate.onClick = [this] { applyFilter(); };
    list.setModel (this);
    list.setRowHeight (22);
    list.setColour (juce::ListBox::backgroundColourId, bg2);
    list.setColour (juce::ListBox::outlineColourId, line);
    browserButton.onClick = [this] { play (true, false); };
    nativeButton.onClick = [this] { play (false, true); };
    abButton.onClick = [this] { play (true, true); };
    stopButton.onClick = [this] { engine.stopClip(); playingWhat = {}; status.setText ("Stopped", juce::dontSendNotification); };
    browserButton.setEnabled (renders.isDirectory());
    abButton.setEnabled (renders.isDirectory());

    status.setColour (juce::Label::textColourId, mint);
    for (auto* c : std::initializer_list<juce::Component*> { &title, &info, &status, &filter, &onlyDeliberate, &list, &browserButton, &nativeButton, &abButton, &stopButton })
        addAndMakeVisible (c);
    applyFilter();
}

void SoundAbPanel::paint (juce::Graphics& g)
{
    g.setColour (line);
    g.drawHorizontalLine (0, 0.0f, static_cast<float> (getWidth()));
}

void SoundAbPanel::resized()
{
    auto area = getLocalBounds().reduced (12, 10);
    title.setBounds (area.removeFromTop (22));
    // search, filter and the play buttons on one row at the top, so they are always in view
    auto top = area.removeFromTop (28);
    filter.setBounds (top.removeFromLeft (200));
    top.removeFromLeft (10);
    onlyDeliberate.setBounds (top.removeFromLeft (230));
    top.removeFromLeft (10);
    for (auto* b : { &abButton, &browserButton, &nativeButton, &stopButton })
    {
        b->setBounds (top.removeFromLeft (b == &abButton ? 90 : 72));
        top.removeFromLeft (6);
    }
    area.removeFromTop (6);
    auto side = area.removeFromRight (std::min (320, area.getWidth() / 2)).withTrimmedLeft (10);
    status.setBounds (side.removeFromTop (22));
    info.setBounds (side);
    list.setBounds (area);
}
void SoundAbPanel::applyFilter()
{
    const auto q = filter.getText().trim().toLowerCase();
    shown.clear();
    for (int i = 0; i < static_cast<int> (all.size()); ++i)
    {
        const auto& r = all[static_cast<size_t> (i)];
        if (onlyDeliberate.getToggleState() && ! r.deliberate)
            continue;
        if (q.isNotEmpty() && ! (r.id + " " + r.name + " " + r.cat).toLowerCase().contains (q))
            continue;
        shown.push_back (i);
    }
    list.updateContent();
    list.repaint();
}

void SoundAbPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= static_cast<int> (shown.size()))
        return;
    const auto& r = all[static_cast<size_t> (shown[static_cast<size_t> (row)])];
    if (selected)
        g.fillAll (mint.withAlpha (0.18f));
    g.setColour (r.deliberate ? coral : ink);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ((r.deliberate ? juce::String (juce::CharPointer_UTF8 ("\xe2\x89\xa0  ")) : juce::String ("    ")) + r.name, 8, 0, width - 140, height,
                juce::Justification::centredLeft);
    g.setColour (dim);
    g.drawText (r.cat, width - 130, 0, 122, height, juce::Justification::centredRight);
}

const SoundAbPanel::Row* SoundAbPanel::selectedRow() const
{
    const int row = list.getSelectedRow();
    return row >= 0 && row < static_cast<int> (shown.size()) ? &all[static_cast<size_t> (shown[static_cast<size_t> (row)])] : nullptr;
}

void SoundAbPanel::selectedRowsChanged (int)
{
    if (const auto* r = selectedRow())
    {
        play (true, true); // clicking or arrowing to a sound plays it, as the web app's sound picker does
        const auto it = deliberate.find (r->id);
        info.setText (r->name + " (" + r->id + ")\n\n"
                          + (it != deliberate.end() ? "Deliberately different from the browser:\n" + it->second
                                                    : juce::String ("Matches the browser within the golden check's tolerances.")),
                      juce::dontSendNotification);
    }
}

void SoundAbPanel::listBoxItemDoubleClicked (int, const juce::MouseEvent&) { play (true, true); }

void SoundAbPanel::timerCallback()
{
    if (! engine.isClipPlaying())
    {
        stopTimer();
        status.setText (playingWhat.isNotEmpty() ? "Done: " + playingWhat : juce::String(), juce::dontSendNotification);
    }
}

juce::String SoundAbPanel::selfTest (const juce::String& id)
{
    for (size_t row = 0; row < shown.size(); ++row)
        if (all[static_cast<size_t> (shown[row])].id == id)
        {
            list.selectRow (static_cast<int> (row)); // plays A/B
            return "selected " + id + "; device running: " + juce::String (engine.isDeviceRunning() ? "yes" : "no") + ", rate "
                 + juce::String (engine.getSampleRate()) + "; clip playing: " + juce::String (engine.isClipPlaying() ? "yes" : "no")
                 + "; status: " + status.getText();
        }
    return "no sound " + id;
}

std::vector<float> SoundAbPanel::browserRender (const juce::String& id, double rate) const
{
    juce::MemoryBlock data;
    if (! renders.getChildFile (id + ".f32").loadFileAsData (data) || data.getSize() < sizeof (float))
        return {};
    const auto* x = static_cast<const float*> (data.getData());
    const int n = static_cast<int> (data.getSize() / sizeof (float));
    const double ratio = 44100.0 / rate; // the renders are 44.1 kHz
    std::vector<float> out (static_cast<size_t> (n / ratio));
    juce::LagrangeInterpolator interpolator;
    interpolator.process (ratio, x, out.data(), static_cast<int> (out.size()), n, 0);
    return out;
}

std::vector<float> SoundAbPanel::nativeRender (const juce::String& id, double rate) const
{
    engine::RenderOneOptions o;
    o.sampleRate = rate;
    o.seed = 1; // the seed the browser renders used
    return engine::renderOne (id, o);
}

void SoundAbPanel::play (bool browser, bool native)
{
    const auto* r = selectedRow();
    if (r == nullptr)
        return;
    const double rate = engine.getSampleRate();
    auto clip = std::make_shared<AudioEngine::Clip>();
    const auto append = [&clip] (const std::vector<float>& x)
    {
        clip->left.insert (clip->left.end(), x.begin(), x.end());
        clip->right.insert (clip->right.end(), x.begin(), x.end());
    };
    if (browser)
        append (browserRender (r->id, rate));
    if (browser && native)
        append (std::vector<float> (static_cast<size_t> (rate * 0.3), 0.0f)); // a short gap between them
    if (native)
        append (nativeRender (r->id, rate));
    if (clip->left.empty())
    {
        status.setText ("Nothing to play: no browser render for " + r->id, juce::dontSendNotification);
        return;
    }
    if (! engine.isDeviceRunning())
    {
        status.setText ("No audio device is running: open Audio settings", juce::dontSendNotification);
        return;
    }
    playingWhat = r->name + (browser && native ? " (browser, then Beatbench)" : browser ? " (browser)" : " (Beatbench)");
    status.setText ("Playing " + playingWhat, juce::dontSendNotification);
    engine.playClip (std::move (clip));
    startTimerHz (10);
}
} // namespace bb
