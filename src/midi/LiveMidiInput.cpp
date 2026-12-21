#include "midi/LiveMidiInput.h"

#include "model/JsValue.h"

namespace bb::midi
{
LiveMidiInput::LiveMidiInput (engine::LivePlayer& p) : player (p) { table.store (std::make_shared<const Table>()); }

LiveMidiInput::~LiveMidiInput()
{
    std::vector<std::unique_ptr<juce::MidiInput>> closing;
    {
        const std::scoped_lock g (lock);
        closing = std::move (inputs);
    }
    for (auto& i : closing)
        i->stop();
}

std::vector<LiveMidiInput::Device> LiveMidiInput::devices() const
{
    std::vector<Device> out;
    const std::scoped_lock g (lock);
    for (auto& d : juce::MidiInput::getAvailableDevices())
    {
        bool open = false;
        for (auto& i : inputs)
            open = open || i->getIdentifier() == d.identifier;
        out.push_back ({ d.identifier, d.name, ! disabled.contains (d.identifier), open });
    }
    return out;
}

void LiveMidiInput::setDisabled (const juce::StringArray& ids)
{
    {
        const std::scoped_lock g (lock);
        disabled = ids;
    }
    refresh();
}

void LiveMidiInput::refresh()
{
    const auto available = juce::MidiInput::getAvailableDevices();
    std::vector<std::unique_ptr<juce::MidiInput>> closing;
    std::vector<juce::MidiDeviceInfo> toOpen;
    {
        const std::scoped_lock g (lock);
        // close what is gone or switched off
        for (auto it = inputs.begin(); it != inputs.end();)
        {
            bool keep = ! disabled.contains ((*it)->getIdentifier());
            bool there = false;
            for (auto& d : available)
                there = there || d.identifier == (*it)->getIdentifier();
            if (! keep || ! there)
            {
                closing.push_back (std::move (*it));
                it = inputs.erase (it);
            }
            else
                ++it;
        }
        for (auto& d : available)
        {
            bool open = false;
            for (auto& i : inputs)
                open = open || i->getIdentifier() == d.identifier;
            if (! open && ! disabled.contains (d.identifier))
                toOpen.push_back (d);
        }
    }
    for (auto& i : closing)
        i->stop();
    for (auto& d : toOpen)
        if (auto in = juce::MidiInput::openDevice (d.identifier, this))
        {
            in->start();
            const std::scoped_lock g (lock);
            inputs.push_back (std::move (in));
        }
}

void LiveMidiInput::setProject (const juce::var& S)
{
    auto t = std::make_shared<Table>();
    t->routes = routesOf (S);
    t->selected = js::get (S, "sel").toString();
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            if (js::get (c, "type").toString() != "vocal")
                t->channels.add (js::get (c, "id").toString());
    table.store (std::move (t));
}

void LiveMidiInput::handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& m)
{
    handle (source->getIdentifier(), source->getName(), m, juce::Time::getMillisecondCounterHiRes());
}

void LiveMidiInput::off (const juce::String& dev, int ch, int note, double timeMs)
{
    // (lock held) every live note this key started goes off
    const auto k = dev + "|" + juce::String (ch) + "|" + juce::String (note);
    auto it = held.find (k);
    if (it == held.end() || it->second.empty())
        return;
    auto first = it->second.front();
    for (auto& [key, s] : it->second)
    {
        engine::LivePlayer::LiveEvent e;
        e.type = engine::LivePlayer::LiveEvent::noteOff;
        e.key = key;
        player.live (e);
        releasing.emplace_back (key, dev + "|" + juce::String (ch));
    }
    // a few let-go keys are kept so their release follows the wheel; older ones are done
    while (releasing.size() > 64)
    {
        bendRangeOf.erase (releasing.front().first);
        releasing.erase (releasing.begin());
    }
    held.erase (it);
    auto s = first.second;
    s.on = false;
    s.timeMs = timeMs;
    s.firstKey = first.first;
    seen.push_back (s);
}

void LiveMidiInput::handle (const juce::String& dev, const juce::String& devName, const juce::MidiMessage& m, double timeMs)
{
    const int ch = m.getChannel();
    const auto padKey = dev + "|" + juce::String (ch);
    const std::scoped_lock g (lock);
    // MIDI learn: CCs (other than the pedal) are controls; notes are too while learning or when mapped
    if (m.isController() && ! m.isSustainPedalOn() && ! m.isSustainPedalOff() && ! m.isAllNotesOff() && ! m.isAllSoundOff())
    {
        controls.push_back ({ dev, devName, ch, false, m.getControllerNumber(), m.getControllerValue() });
        return;
    }
    if ((m.isNoteOn() || m.isNoteOff()) && (learning.load() || isMapped (devName, m.getNoteNumber())))
    {
        controls.push_back ({ dev, devName, ch, true, m.getNoteNumber(), m.isNoteOn() ? m.getVelocity() : 0 });
        return;
    }
    if (m.isNoteOn())
    {
        const auto t = table.load();
        Seen s;
        s.deviceId = dev;
        s.deviceName = devName;
        s.channel = ch;
        s.note = m.getNoteNumber();
        s.velocity = m.getVelocity() / 127.0;
        s.timeMs = timeMs;
        // a key pressed again while still held: the old note goes first
        off (dev, ch, s.note, timeMs);
        auto& list = held[dev + "|" + juce::String (ch) + "|" + juce::String (s.note)];
        for (auto& h : resolve (t->routes, t->channels, t->selected, dev, devName, ch, s.note, m.getVelocity()))
        {
            engine::LivePlayer::LiveEvent e;
            e.type = engine::LivePlayer::LiveEvent::noteOn;
            h.channel.copyToUTF8 (e.channel, sizeof (e.channel));
            e.note = h.note;
            e.velocity = static_cast<float> (h.velocity);
            e.key = ++nextKey;
            player.live (e);
            // its route's bend range; a note pressed while the wheel is off centre starts bent
            const double range = h.route >= 0 && h.route < static_cast<int> (t->routes.size()) ? t->routes[static_cast<size_t> (h.route)].bendRange : 2.0;
            bendRangeOf[e.key] = range;
            if (const auto w = wheel.find (padKey); w != wheel.end() && w->second != 8192)
                bendKey (e.key, range, w->second);
            s.targets.emplace_back (h.channel, h.note);
            list.emplace_back (e.key, s);
        }
        if (! list.empty())
            s.firstKey = list.front().first;
        seen.push_back (s);
    }
    else if (m.isNoteOff())
    {
        if (pedal[padKey])
            pedalHeld[padKey].push_back (juce::String (m.getNoteNumber()));
        else
            off (dev, ch, m.getNoteNumber(), timeMs);
    }
    else if (m.isPitchWheel())
    {
        // every note this device's MIDI channel holds (or is letting go) bends, each by its route's range
        const int v = m.getPitchWheelValue();
        wheel[padKey] = v;
        for (auto& [k, list] : held)
            if (k.startsWith (padKey + "|"))
                for (auto& [key, s] : list)
                {
                    juce::ignoreUnused (s);
                    const auto r = bendRangeOf.find (key);
                    bendKey (key, r != bendRangeOf.end() ? r->second : 2.0, v);
                }
        for (auto& [key, ch2] : releasing)
            if (ch2 == padKey)
            {
                const auto r = bendRangeOf.find (key);
                bendKey (key, r != bendRangeOf.end() ? r->second : 2.0, v);
            }
    }
    else if (m.isSustainPedalOn())
        pedal[padKey] = true;
    else if (m.isSustainPedalOff())
    {
        pedal[padKey] = false;
        for (auto& n : pedalHeld[padKey])
            off (dev, ch, n.getIntValue(), timeMs);
        pedalHeld.erase (padKey);
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        std::vector<int> notes;
        for (auto& [k, v] : held)
            if (k.startsWith (padKey + "|"))
                notes.push_back (k.fromLastOccurrenceOf ("|", false, false).getIntValue());
        for (auto n : notes)
            off (dev, ch, n, timeMs);
        pedalHeld.erase (padKey);
    }
}

bool LiveMidiInput::isMapped (const juce::String& devName, int note) const
{
    for (auto& [d, n] : mappedNotes)
        if (n == note && (d.isEmpty() || d == devName))
            return true;
    return false;
}

void LiveMidiInput::setMappedNotes (std::vector<std::pair<juce::String, int>> v)
{
    const std::scoped_lock g (lock);
    mappedNotes = std::move (v);
}

std::vector<LiveMidiInput::Control> LiveMidiInput::takeControls()
{
    const std::scoped_lock g (lock);
    std::vector<Control> out;
    out.swap (controls);
    return out;
}

void LiveMidiInput::panic()
{
    {
        const std::scoped_lock g (lock);
        held.clear();
        pedalHeld.clear();
        pedal.clear();
        wheel.clear();
        bendRangeOf.clear();
        releasing.clear();
    }
    engine::LivePlayer::LiveEvent e;
    e.type = engine::LivePlayer::LiveEvent::panic;
    player.live (e);
}

void LiveMidiInput::bendKey (juce::uint32 key, double range, int wheelValue)
{
    // (lock held) 8192 is the centre; the wheel's ends are +-range semitones
    engine::LivePlayer::LiveEvent e;
    e.type = engine::LivePlayer::LiveEvent::bend;
    e.key = key;
    e.cents = static_cast<float> ((wheelValue - 8192) / (wheelValue >= 8192 ? 8191.0 : 8192.0) * range * 100);
    player.live (e);
}

juce::StringArray LiveMidiInput::targetsOf (const juce::String& dev, const juce::String& devName, int ch) const
{
    const auto t = table.load();
    juce::StringArray out;
    if (t == nullptr)
        return out;
    for (int note = 0; note < 128; ++note)
        for (auto& h : resolve (t->routes, t->channels, t->selected, dev, devName, ch, note, 100))
            out.addIfNotAlreadyThere (h.channel);
    return out;
}

std::vector<LiveMidiInput::Seen> LiveMidiInput::takeSeen()
{
    const std::scoped_lock g (lock);
    std::vector<Seen> out;
    out.swap (seen);
    return out;
}
} // namespace bb::midi
