#include "ui/SoundPicker.h"

#include "ui/Theme.h"

namespace bb::ui
{
namespace
{
juce::Colour hexColour (const juce::String& s) { return juce::Colour (0xff000000u | static_cast<juce::uint32> (s.trimCharactersAtStart ("#").getHexValue32())); }
juce::Colour accentOf (juce::Component& c)
{
    auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&c.getLookAndFeel());
    return lf != nullptr ? lf->accent() : juce::Colour (0xff5fd6bd);
}
constexpr int catsW = 196, headH = 100, footH = 62, rowH = 46;
juce::Rectangle<float> hearButton (int h) { return juce::Rectangle<float> (10, static_cast<float> (h) / 2 - 14, 28, 28); }
}

SoundPicker::SoundPicker()
{
    setWantsKeyboardFocus (true);
    search.setTextToShowWhenEmpty ("Search: a name, a feel, a genre...", colours::dim);
    search.setFont (font (Face::interRegular, 14));
    search.setIndents (10, 7);
    search.setTitle ("Search sounds");
    search.setSelectAllWhenFocused (false);
    search.addKeyListener (this);
    search.onTextChange = [this]
    {
        if (search.getText().trim().isNotEmpty() && catList.getSelectedRow() != 0)
            catList.selectRow (0); // (a search looks everywhere)
        else
            fill();
    };
    nature.setTooltip ("Synthetic sounds are made by Beatbench's synths; organic ones are recordings of real instruments");
    nature.onChange = [this] (int) { fillCats(); fill(); };
    catList.setModel (&catModel);
    catList.setRowHeight (28);
    list.setModel (&soundModel);
    list.setRowHeight (rowH);
    for (auto* l : { &catList, &list })
    {
        l->setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        l->setWantsKeyboardFocus (false);
    }
    beat.setTooltip ("The channel plays the sound you click right away, with its own notes, while the beat runs. Cancel puts its old sound back.");
    beat.onClick = [this]
    {
        if (beat.getToggleState())
        {
            if (host.stopPreview)
                host.stopPreview();
            if (host.isPlaying && ! host.isPlaying() && host.togglePlay)
                host.togglePlay();
            hear (list.getSelectedRow());
        }
        else
            stopTrying();
        refreshButtons();
    };
    play.onClick = [this] { if (host.togglePlay) host.togglePlay(); refreshButtons(); };
    play.setTooltip ("Play or stop the beat (Space, while the search is empty)");
    cancel.onClick = closeBtn.onClick = [this] { close(); };
    use.onClick = [this] { choose(); };
    for (auto* c : std::initializer_list<juce::Component*> { &search, &nature, &catList, &list, &beat, &play, &cancel, &use, &closeBtn })
        addAndMakeVisible (c);
}

SoundPicker::~SoundPicker()
{
    search.removeKeyListener (this);
    catList.setModel (nullptr);
    list.setModel (nullptr);
}

void SoundPicker::open (Request r)
{
    if (isVisible())
        close();
    req = std::move (r);
    heard = {};
    trying = sounding = false;
    beat.setToggleState (false, juce::dontSendNotification);
    beat.setVisible (req.tryOut != nullptr);
    use.setColour (juce::TextButton::buttonColourId, accentOf (*this).withAlpha (.55f));
    {
        const juce::ScopedValueSetter<bool> q (quiet, true);
        search.setText ({}, false);
        nature.setChosen (0);
        fillCats();
        // its sound's category first: what you'd swap it for is nearly always there
        const auto* now = model::SoundCatalog::builtIn().find (req.current);
        int at = 0;
        for (size_t i = 0; i < cats.size(); ++i)
            if (now != nullptr && cats[i].name == now->cat)
                at = static_cast<int> (i);
        catList.selectRow (at);
        fill();
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].id() == req.current)
            {
                list.selectRow (static_cast<int> (i));
                list.scrollToEnsureRowIsOnscreen (juce::jmin (static_cast<int> (rows.size()) - 1, static_cast<int> (i) + 3));
            }
    }
    refreshButtons();
    resized();
    setVisible (true);
    toFront (false);
    search.grabKeyboardFocus();
    startTimerHz (15);
}

void SoundPicker::fillCats()
{
    const auto& cat = model::SoundCatalog::builtIn();
    const auto n = static_cast<model::SoundNature> (nature.getChosen());
    const auto was = juce::isPositiveAndBelow (catList.getSelectedRow(), static_cast<int> (cats.size())) ? cats[static_cast<size_t> (catList.getSelectedRow())].name : juce::String();
    cats.clear();
    cats.push_back ({ {}, colours::ink, 0, false });
    for (auto& c : cat.categories())
        if (const int k = static_cast<int> (cat.inCategory (c.name, n).size()); k > 0)
        {
            cats.push_back ({ c.name, hexColour (c.color), k, false });
            cats[0].sounds += k;
        }
    if (req.pickMine && host.library != nullptr && ! host.library->allItems().empty())
        cats.push_back ({ "My sounds", colours::sun, static_cast<int> (host.library->allItems().size()), true });
    catList.updateContent();
    int at = 0;
    for (size_t i = 0; i < cats.size(); ++i)
        if (cats[i].name == was)
            at = static_cast<int> (i);
    const juce::ScopedValueSetter<bool> q (quiet, true);
    catList.selectRow (at);
    catList.repaint();
}

void SoundPicker::fill()
{
    const auto& cat = model::SoundCatalog::builtIn();
    const auto n = static_cast<model::SoundNature> (nature.getChosen());
    const auto q = search.getText().trim();
    const auto was = selectedId();
    const int c = juce::jlimit (0, std::max (0, static_cast<int> (cats.size()) - 1), catList.getSelectedRow());
    rows.clear();
    const bool mine = req.pickMine && host.library != nullptr;
    if (q.isNotEmpty())
    {
        if (mine)
            for (auto* it : host.library->search (q, 40))
                rows.push_back ({ nullptr, it });
        for (auto* s : cat.search (q, 500, n))
            rows.push_back ({ s, nullptr });
    }
    else if (! cats.empty() && cats[static_cast<size_t> (c)].mine)
    {
        for (auto& it : host.library->allItems())
            rows.push_back ({ nullptr, &it });
        std::sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b) { return a.mine->name.compareNatural (b.mine->name) < 0; });
    }
    else
        for (auto& k : cat.categories())
            if (c == 0 || k.name == cats[static_cast<size_t> (c)].name)
                for (auto* s : cat.inCategory (k.name, n))
                    rows.push_back ({ s, nullptr });
    const juce::ScopedValueSetter<bool> hush (quiet, true);
    list.updateContent();
    list.deselectAllRows();
    for (size_t i = 0; i < rows.size(); ++i)
        if (was.isNotEmpty() && rows[i].id() == was)
            list.selectRow (static_cast<int> (i));
    if (list.getSelectedRow() < 0)
        list.getViewport()->setViewPosition (0, 0);
    list.repaint();
    refreshButtons();
    repaint (panel());
}

juce::String SoundPicker::selectedId() const
{
    const int r = list.getSelectedRow();
    return juce::isPositiveAndBelow (r, static_cast<int> (rows.size())) ? rows[static_cast<size_t> (r)].id() : juce::String();
}

void SoundPicker::hear (int r)
{
    if (! juce::isPositiveAndBelow (r, static_cast<int> (rows.size())))
        return;
    const auto& row = rows[static_cast<size_t> (r)];
    heard = row.id();
    heardAt = juce::Time::getMillisecondCounter();
    if (row.sound != nullptr && beat.getToggleState() && req.tryOut)
    {
        trying = true;
        req.tryOut (row.sound->id);
    }
    else if (row.sound != nullptr)
    {
        if (host.preview)
            host.preview (row.sound->id);
    }
    else if (host.previewMine)
        host.previewMine (row.mine->sid);
    list.repaint();
}

void SoundPicker::stopTrying()
{
    if (std::exchange (trying, false) && req.tryOut)
        req.tryOut ({});
}

void SoundPicker::choose()
{
    const int r = list.getSelectedRow();
    if (! juce::isPositiveAndBelow (r, static_cast<int> (rows.size())))
        return;
    const auto row = rows[static_cast<size_t> (r)];
    stopTrying(); // (its own sound back first: choosing is one undo step from there)
    const auto done = req;
    const auto id = row.id();
    const bool mine = row.mine != nullptr;
    finish();
    if (mine ? static_cast<bool> (done.pickMine) : static_cast<bool> (done.pick))
        (mine ? done.pickMine : done.pick) (id);
}

bool SoundPicker::chooseForTest (const juce::String& id)
{
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].id() == id)
        {
            list.selectRow (static_cast<int> (i));
            choose();
            return true;
        }
    return false;
}

void SoundPicker::close()
{
    stopTrying();
    finish();
}

void SoundPicker::finish()
{
    if (host.stopPreview)
        host.stopPreview();
    stopTimer();
    setVisible (false);
    req = {};
    if (host.onClosed)
        host.onClosed();
}

void SoundPicker::refreshButtons()
{
    use.setEnabled (selectedId().isNotEmpty());
    const bool on = host.isPlaying && host.isPlaying();
    play.setButtonText (juce::String (juce::CharPointer_UTF8 (on ? "\xe2\x96\xa0  Stop the beat" : "\xe2\x96\xb6  Play the beat")));
}

void SoundPicker::timerCallback()
{
    // the row being heard shows Stop while it sounds
    const bool now = host.isPreviewing && host.isPreviewing() && juce::Time::getMillisecondCounter() - heardAt > 60;
    if (now != sounding)
    {
        sounding = now;
        list.repaint();
    }
    refreshButtons();
}

juce::Rectangle<int> SoundPicker::panel() const
{
    return getLocalBounds().withSizeKeepingCentre (std::min (820, getWidth() - 24), std::min (600, getHeight() - 24));
}

void SoundPicker::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (.45f));
    const auto d = panel().toFloat();
    {
        juce::Path shape;
        shape.addRoundedRectangle (d, 14);
        juce::DropShadow (juce::Colours::black.withAlpha (.55f), 30, { 0, 10 }).drawForPath (g, shape);
    }
    g.setColour (colours::bg2);
    g.fillRoundedRectangle (d, 14);
    // the categories' column and the footer
    auto body = d.withTrimmedTop (headH).withTrimmedBottom (footH);
    g.setColour (colours::bg1);
    g.fillRect (body.withWidth (catsW));
    g.setColour (colours::bg0.withAlpha (.45f));
    g.fillRect (body.withTrimmedLeft (catsW));
    g.setColour (colours::line.withAlpha (.8f));
    g.fillRect (d.getX(), body.getY(), d.getWidth(), 1.0f);
    g.fillRect (d.getX(), body.getBottom(), d.getWidth(), 1.0f);
    g.fillRect (d.getX() + catsW, body.getY(), 1.0f, body.getHeight());
    g.drawRoundedRectangle (d, 14, 1);
    g.setColour (colours::ink);
    g.setFont (font (Face::groteskBold, 19));
    g.drawText (req.title, d.withHeight (50).withTrimmedLeft (20).withTrimmedRight (290), juce::Justification::centredLeft, true);
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 12));
    g.drawText ("Click or use the arrow keys to hear one, Enter to use it", d.withHeight (50).withTrimmedRight (52), juce::Justification::centredRight, true);
    if (rows.empty())
        drawEmptyHint (g, body.withTrimmedLeft (catsW).toNearestInt(), "No sound matches. Try another word, or All instead of one kind");
}

void SoundPicker::resized()
{
    const auto d = panel();
    closeBtn.setBounds (d.getRight() - 42, d.getY() + 11, 28, 28);
    auto head = d.withHeight (headH).withTrimmedTop (52).reduced (16, 0).withHeight (34);
    nature.setBounds (head.removeFromRight (250));
    head.removeFromRight (10);
    search.setBounds (head);
    auto body = d.withTrimmedTop (headH + 1).withTrimmedBottom (footH);
    catList.setBounds (body.removeFromLeft (catsW).reduced (6, 6));
    list.setBounds (body.withTrimmedLeft (1).reduced (6, 6));
    auto foot = d.withTrimmedTop (d.getHeight() - footH).reduced (16, 14);
    use.setBounds (foot.removeFromRight (140));
    foot.removeFromRight (8);
    cancel.setBounds (foot.removeFromRight (84));
    play.setBounds (foot.removeFromLeft (140));
    foot.removeFromLeft (12);
    beat.setBounds (foot.removeFromLeft (190));
}

void SoundPicker::mouseDown (const juce::MouseEvent& e)
{
    if (! panel().contains (e.getPosition()))
        close();
}

bool SoundPicker::keyPressed (const juce::KeyPress& k) { handleKey (k, false); return true; } // (nothing goes on to the windows behind)
bool SoundPicker::keyPressed (const juce::KeyPress& k, juce::Component*) { return handleKey (k, true); }

bool SoundPicker::handleKey (const juce::KeyPress& k, bool typing)
{
    if (k == juce::KeyPress::escapeKey)
    {
        close();
        return true;
    }
    if (k == juce::KeyPress::returnKey)
    {
        if (list.getSelectedRow() < 0 && ! rows.empty())
            list.selectRow (0); // (a search's best match)
        choose();
        return true;
    }
    const int page = std::max (1, list.getHeight() / rowH - 1);
    const int by = k == juce::KeyPress::downKey ? 1 : k == juce::KeyPress::upKey ? -1 : k == juce::KeyPress::pageDownKey ? page : k == juce::KeyPress::pageUpKey ? -page : 0;
    if (by != 0 && ! rows.empty())
    {
        list.selectRow (juce::jlimit (0, count() - 1, list.getSelectedRow() < 0 ? (by > 0 ? 0 : count() - 1) : list.getSelectedRow() + by));
        return true;
    }
    if (k == juce::KeyPress::spaceKey && (! typing || search.isEmpty()))
    {
        play.onClick();
        return true;
    }
    return false;
}

// ---- the two lists ----

juce::String SoundPicker::Cats::getNameForRow (int row)
{
    return juce::isPositiveAndBelow (row, getNumRows()) ? (row == 0 ? juce::String ("All sounds") : owner.cats[static_cast<size_t> (row)].name) : juce::String();
}

void SoundPicker::Cats::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool on)
{
    if (! juce::isPositiveAndBelow (row, getNumRows()))
        return;
    const auto& c = owner.cats[static_cast<size_t> (row)];
    if (on)
    {
        g.setColour (accentOf (owner).withAlpha (.2f));
        g.fillRoundedRectangle (juce::Rectangle<int> (2, 1, w - 4, h - 2).toFloat(), 6);
    }
    g.setColour (c.colour);
    g.fillEllipse (12, static_cast<float> (h) / 2 - 4, 8, 8);
    g.setColour (on ? colours::ink : colours::ink.withAlpha (.85f));
    g.setFont (font (on ? Face::interSemiBold : Face::interRegular, 13.5f));
    g.drawText (getNameForRow (row), 30, 0, w - 72, h, juce::Justification::centredLeft, true);
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 12));
    g.drawText (juce::String (c.sounds), w - 44, 0, 36, h, juce::Justification::centredRight, false);
}

void SoundPicker::Cats::selectedRowsChanged (int row)
{
    if (row < 0 || owner.quiet)
        return;
    if (row > 0 && ! owner.search.isEmpty())
        owner.search.setText ({}, false);
    owner.fill();
}

juce::String SoundPicker::Sounds::getNameForRow (int row) { return juce::isPositiveAndBelow (row, getNumRows()) ? owner.rows[static_cast<size_t> (row)].name() : juce::String(); }

void SoundPicker::Sounds::paintListBoxItem (int r, juce::Graphics& g, int w, int h, bool on)
{
    if (! juce::isPositiveAndBelow (r, getNumRows()))
        return;
    const auto& row = owner.rows[static_cast<size_t> (r)];
    const auto accent = accentOf (owner);
    const auto colour = row.sound != nullptr ? hexColour (row.sound->color) : colours::sun;
    if (on)
    {
        g.setColour (accent.withAlpha (.16f));
        g.fillRoundedRectangle (juce::Rectangle<int> (2, 1, w - 4, h - 2).toFloat(), 7);
        g.setColour (accent.withAlpha (.5f));
        g.drawRoundedRectangle (juce::Rectangle<int> (2, 1, w - 4, h - 2).toFloat().reduced (.5f), 7, 1);
    }
    // hear it: a play button in the sound's colour, a stop square while it sounds
    const auto b = hearButton (h);
    const bool sounds = owner.sounding && row.id() == owner.heard;
    g.setColour (colour.withAlpha (sounds ? .95f : .22f));
    g.fillEllipse (b);
    g.setColour (sounds ? colours::bg0 : colour.brighter (.2f));
    if (sounds)
        g.fillRect (b.withSizeKeepingCentre (9, 9));
    else
    {
        juce::Path p;
        p.addTriangle (b.getCentreX() - 4, b.getCentreY() - 6, b.getCentreX() - 4, b.getCentreY() + 6, b.getCentreX() + 6.5f, b.getCentreY());
        g.fillPath (p);
    }
    // on the right: the one it has now, and what kind of sound it is
    int right = w - 12;
    const auto pill = [&] (const juce::String& t, juce::Colour c)
    {
        g.setFont (font (Face::interMedium, 11.5f));
        const int pw = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), t) + 16;
        const juce::Rectangle<int> p (right - pw, h / 2 - 9, pw, 18);
        g.setColour (c.withAlpha (.16f));
        g.fillRoundedRectangle (p.toFloat(), 9);
        g.setColour (c);
        g.drawText (t, p, juce::Justification::centred, false);
        right -= pw + 6;
    };
    if (row.sound != nullptr && row.sound->organic())
        pill ("Organic", juce::Colour (0xff8fe0a0));
    if (row.mine != nullptr)
        pill ("Mine", colours::sun);
    if (row.id() == owner.req.current)
        pill ("Now", accent);
    const int x = 48, tw = right - x - 4;
    g.setColour (colours::ink);
    g.setFont (font (Face::interSemiBold, 14));
    g.drawText (row.name(), x, 5, tw, 19, juce::Justification::centredLeft, true);
    juce::String about;
    if (row.sound != nullptr)
        about = (owner.catList.getSelectedRow() <= 0 ? row.sound->cat + (row.sound->desc.isNotEmpty() ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) : juce::String()) : juce::String()) + row.sound->desc;
    else if (owner.host.library != nullptr)
        about = (row.mine->folder.isEmpty() ? juce::String ("My sounds") : owner.host.library->path (row.mine->folder)) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + juce::String (row.mine->dur, 1) + " s";
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 12));
    g.drawText (about, x, 24, tw, 16, juce::Justification::centredLeft, true);
}

void SoundPicker::Sounds::listBoxItemClicked (int r, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (r, getNumRows()) || e.getNumberOfClicks() > 1)
        return;
    const bool same = owner.rows[static_cast<size_t> (r)].id() == owner.heard;
    if (e.getEventRelativeTo (&owner.list).x < 46 && same && owner.sounding && owner.host.stopPreview)
        owner.host.stopPreview(); // its stop square
    else if (! same || juce::Time::getMillisecondCounter() - owner.heardAt > 40)
        owner.hear (r); // (a new row was heard as it was selected, just now: not twice)
}

void SoundPicker::Sounds::selectedRowsChanged (int r)
{
    owner.refreshButtons();
    if (r >= 0 && ! owner.quiet)
        owner.hear (r);
}
} // namespace bb::ui
