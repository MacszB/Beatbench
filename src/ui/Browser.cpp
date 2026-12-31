#include "ui/Browser.h"

#include "model/JsValue.h"

namespace bb::ui
{
namespace
{
const juce::Colour pcol[] = { juce::Colour (0xfff0717d), juce::Colour (0xff5fd6bd), juce::Colour (0xff8193f5), juce::Colour (0xfff3a65f),
                              juce::Colour (0xffcf86ec), juce::Colour (0xffe9cf6a), juce::Colour (0xff6fd3e2), juce::Colour (0xfff08fb5) }; // B.PCOL
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }
// samples.js colorOf: a sample's colour from its name
juce::Colour smpColour (const juce::String& name)
{
    static const char* c[] = { "#f2b84b", "#f08a5d", "#e7cf73", "#9fd36b", "#6fc7d9", "#8fa2ff", "#c58df0", "#f28fb7" };
    uint32_t h = 0;
    for (auto p = name.getCharPointer(); ! p.isEmpty(); ++p)
        h = h * 31 + static_cast<uint32_t> (*p);
    return hex (c[h % 8]);
}
// picker.js durT
juce::String durText (double s)
{
    if (s <= 0)
        return {};
    if (s < 1)
        return juce::String (juce::roundToInt (s * 1000)) + " ms";
    if (s < 60)
        return juce::String (s, 1) + " s";
    return juce::String (static_cast<int> (s / 60)) + ":" + juce::String (juce::roundToInt (std::fmod (s, 60))).paddedLeft ('0', 2);
}
const juce::Colour folderColour (0xfff2b84b), battleColour (0xffff6b57);
} // namespace

Browser::Browser()
{
    search.setTextToShowWhenEmpty ("Search", colours::dim);
    search.setFont (font (Face::interRegular, 14));
    search.setIndents (10, 7);
    search.setTitle ("Search the browser");
    search.onTextChange = [this] { scroll.setCurrentRangeStart (0); rebuild(); };
    search.onEscapeKey = [this] { search.clear(); rebuild(); };
    addAndMakeVisible (search);
    nature.setTitle ("Which built-in sounds are listed");
    nature.setTooltip ("Which built-in sounds are listed: synthetic (made by the computer), organic (recordings of real instruments) or all of them");
    nature.onChange = [this] (int)
    {
        scroll.setCurrentRangeStart (0);
        rebuild();
        if (onSoundNatureChanged)
            onSoundNatureChanged();
    };
    addAndMakeVisible (nature);
    scroll.addListener (this);
    scroll.setAutoHide (true);
    addAndMakeVisible (scroll);
    rebuild();
}

void Browser::setProject (const juce::var& p)
{
    project = p;
    rebuild();
}

juce::StringArray Browser::openCategories() const
{
    juce::StringArray a;
    for (auto& c : open)
        a.add (c);
    return a;
}

void Browser::setOpenCategories (const juce::StringArray& names)
{
    open.clear();
    for (auto& n : names)
        open.insert (n);
    rebuild();
}

void Browser::setSoundNature (model::SoundNature n)
{
    nature.setChosen (static_cast<int> (n));
    rebuild();
}

juce::StringArray Browser::soundsForTest() const
{
    juce::StringArray ids;
    for (auto& r : rows)
        if (r.kind == Kind::sound)
            ids.add (r.id);
    return ids;
}

void Browser::rebuild()
{
    const auto& cat = model::SoundCatalog::builtIn();
    const auto kind = soundNature();
    const auto q = search.getText().trim();
    const auto matches = [&q] (const juce::String& s) { return q.isEmpty() || s.containsIgnoreCase (q); };
    rows.clear();

    rows.push_back ({ Kind::header, {}, "Sounds", {}, {} });
    if (lib != nullptr && q.isNotEmpty())
    {
        const auto hits = lib->search (q, 30);
        if (! hits.empty())
        {
            rows.push_back ({ Kind::sub, {}, "My sounds", {}, {} });
            for (auto* it : hits)
                rows.push_back ({ Kind::libItem, it->id, it->name, (it->folder.isNotEmpty() ? lib->path (it->folder) : juce::String ("My sounds")) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + durText (it->dur), smpColour (it->name) });
        }
    }
    else if (lib != nullptr)
    {
        const bool on = lib->isOpen ({});
        rows.push_back ({ Kind::libRoot, {}, "My sounds", juce::String (lib->count ({})), folderColour, on });
        if (on)
        {
            rows.push_back ({ Kind::libActions, {}, {}, {}, {} });
            if (lib->count ({}) > 0 || ! lib->allFolders().empty())
                libRows (*lib, {}, 1, false);
            else
                rows.push_back ({ Kind::note, {}, "Drop audio files here or press Import", {}, {} });
        }
    }
    battleRows();
    if (q.isNotEmpty())
    {
        const auto hits = cat.search (q, 500, kind);
        if (rows.size() > 1) // (after My sounds or the battle's)
            rows.push_back ({ Kind::sub, {}, "Built in", {}, {} });
        for (size_t i = 0; i < std::min<size_t> (hits.size(), 60); ++i)
            rows.push_back ({ Kind::sound, hits[i]->id, hits[i]->name, hits[i]->cat + (hits[i]->organic() ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 organic")) : juce::String()), hex (hits[i]->color) });
        if (hits.empty())
            rows.push_back ({ Kind::note, {}, kind == model::SoundNature::all ? "No matching sounds" : kind == model::SoundNature::organic ? "No matching organic sounds" : "No matching synthetic sounds", {}, {} });
        else if (hits.size() > 60)
            rows.push_back ({ Kind::note, {}, juce::String (hits.size()) + " matches: refine the search", {}, {} });
    }
    else
    {
        for (auto& c : cat.categories())
        {
            const auto ids = cat.inCategory (c.name, kind);
            if (ids.empty())
                continue; // (no recorded 808s, for one)
            const bool on = open.count (c.name) != 0;
            rows.push_back ({ Kind::category, c.name, c.name, juce::String (ids.size()), hex (c.color), on });
            if (on)
                for (auto* s : ids)
                    rows.push_back ({ Kind::sound, s->id, s->name, {}, hex (s->color) });
        }
    }

    rows.push_back ({ Kind::header, {}, "Patterns", {}, {} });
    int shownPatterns = 0;
    if (auto* pats = js::get (project, "patterns").getArray())
        for (int i = 0; i < pats->size(); ++i)
        {
            const auto& p = pats->getReference (i);
            const auto name = js::get (p, "name").toString();
            if (! matches (name))
                continue;
            const double bars = js::toNumber (p, "len") / 16;
            const auto colour = js::get (p, "color").isString() ? hex (js::get (p, "color").toString()) : pcol[i % 8];
            rows.push_back ({ Kind::pattern, js::get (p, "id").toString(), name, juce::String (bars) + (bars > 1 ? " bars" : " bar"), colour,
                              js::looseEquals (js::get (p, "id"), js::get (project, "cur")) });
            ++shownPatterns;
        }
    if (shownPatterns == 0)
        rows.push_back ({ Kind::note, {}, "No matching patterns", {}, {} });

    rows.push_back ({ Kind::header, {}, "Grooves", {}, {} });
    const auto& grooves = model::SoundCatalog::builtInGrooves();
    int shownGrooves = 0;
    for (size_t i = 0; i < grooves.size(); ++i)
        if (matches (grooves[i].name + grooves[i].tag))
        {
            rows.push_back ({ Kind::groove, juce::String (static_cast<int> (i)), grooves[i].name,
                              grooves[i].tag + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + juce::String (grooves[i].bpm, 0) + " BPM", pcol[i % 8] });
            ++shownGrooves;
        }
    if (shownGrooves == 0)
        rows.push_back ({ Kind::note, {}, "No matching grooves", {}, {} });

    hover = -1;
    resized();
    repaint();
}

void Browser::libRows (model::SoundLibrary& from, const juce::String& parent, int depth, bool ofBattle)
{
    for (auto* f : from.folders (parent))
    {
        const bool on = from.isOpen (f->id);
        Row r { Kind::libFolder, f->id, f->name, juce::String (from.count (f->id)), ofBattle ? battleColour : folderColour, on };
        r.depth = depth;
        r.battle = ofBattle;
        rows.push_back (r);
        if (on)
            libRows (from, f->id, depth + 1, ofBattle);
    }
    for (auto* it : from.items (parent))
    {
        Row r { Kind::libItem, it->id, it->name, durText (it->dur), smpColour (it->name) };
        r.depth = depth;
        r.battle = ofBattle;
        rows.push_back (r);
    }
}

void Browser::battleRows()
{
    if (battle == nullptr)
        return;
    auto& from = battle->sounds();
    if (const auto q = search.getText().trim(); q.isNotEmpty())
    {
        const auto hits = from.search (q, 30);
        if (! hits.empty())
            rows.push_back ({ Kind::sub, {}, "Beatbattles", {}, {} });
        for (auto* it : hits)
        {
            Row r { Kind::libItem, it->id, it->name, (it->folder.isNotEmpty() ? from.path (it->folder) : juce::String ("Beatbattles")) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + durText (it->dur), smpColour (it->name) };
            r.battle = true;
            rows.push_back (r);
        }
        return;
    }
    const bool on = from.isOpen ({});
    const int n = from.count ({});
    rows.push_back ({ Kind::battleRoot, "battle", "Beatbattles", battle->isOn() ? (n > 0 ? juce::String (n) : juce::String ("on")) : juce::String(), battleColour, on });
    if (! on)
        return;
    rows.push_back ({ Kind::battleActions, "battle-actions", {}, {}, {} });
    const auto note = [this] (const char* t) { rows.push_back ({ Kind::note, {}, t, {}, {} }); };
    if (! battle->isOn())
        note ("Sounds for one beat, then gone");
    else if (n == 0)
    {
        note ("Waiting for your kit: press");
        note ("Download ZIP on the site");
    }
    else
        libRows (from, {}, 1, true);
}

// under Import and New folder
static juce::Rectangle<int> aiButton (juce::Rectangle<int> row) { return { row.getX() + 14, row.getY() + 34, 186, 26 }; }

std::vector<std::pair<const char*, int>> Browser::battleButtons() const
{
    if (battle == nullptr || ! battle->isOn())
        return { { "Start a battle", 98 }, { "Import...", 70 } };
    if (battle->sounds().count ({}) == 0)
        return { { "Open site", 72 }, { "Import...", 66 }, { "Finish", 48 } };
    return { { "Add all", 60 }, { "Import...", 66 }, { "Finish", 54 } };
}

juce::StringArray Browser::battleIds (const juce::String& folder) const
{
    juce::StringArray ids;
    if (battle == nullptr)
        return ids;
    for (auto* f : battle->sounds().folders (folder))
        ids.addArray (battleIds (f->id));
    for (auto* it : battle->sounds().items (folder))
        ids.add (it->id);
    return ids;
}

bool Browser::isOnBattle (juce::Point<int> p) const
{
    const int i = rowAt (p.y);
    if (i < 0)
        return false;
    // (the notes under it are its too)
    for (int k = i; k >= 0; --k)
    {
        const auto& r = rows[static_cast<size_t> (k)];
        if (r.battle || r.kind == Kind::battleRoot || r.kind == Kind::battleActions)
            return true;
        if (r.kind != Kind::note)
            return false;
    }
    return false;
}

void Browser::battleMenu (const juce::String& folder)
{
    const auto ids = battleIds (folder);
    const auto* f = battle->sounds().folder (folder);
    const auto count = juce::String (ids.size()) + (ids.size() == 1 ? " sound" : " sounds");
    juce::PopupMenu m;
    m.addSectionHeader (f != nullptr ? f->name : juce::String ("Beatbattles"));
    if (! battle->isOn())
        m.addItem ("Start a battle on beat-battle.net", [this] { if (onBattleStart) onBattleStart(); });
    else
        m.addItem ("Open beat-battle.net", [this] { if (onBattleStart) onBattleStart(); });
    m.addItem ("Import a kit or sounds...", [this] { if (onBattleImport) onBattleImport(); });
    if (! ids.isEmpty())
    {
        m.addSeparator();
        m.addItem ("Add its " + count + " to the channel rack", [this, ids] { if (onBattleAdd) onBattleAdd (ids); });
        m.addItem ("Keep its " + count + " in My sounds", [this, ids] { if (onBattleKeep) onBattleKeep (ids); });
        if (f != nullptr)
            m.addItem ("Remove this kit", [this, folder, name = f->name]
            {
                battle->sounds().deleteFolder (folder);
                if (onToast)
                    onToast (name + " removed", [this] { battle->sounds().undo(); });
            });
    }
    if (battle->isOn())
    {
        m.addSeparator();
        m.addItem ("Finish the battle", [this] { if (onBattleFinish) onBattleFinish(); });
    }
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

juce::String Browser::libFolderAt (juce::Point<int> p) const
{
    const int i = rowAt (p.y);
    if (i < 0 || lib == nullptr)
        return {};
    const auto& r = rows[static_cast<size_t> (i)];
    if (r.battle)
        return {};
    if (r.kind == Kind::libFolder)
        return r.id;
    if (r.kind == Kind::libItem)
        if (auto* it = lib->item (r.id))
            return it->folder;
    return {};
}

int Browser::rowHeight (const Row& r) const
{
    switch (r.kind)
    {
        case Kind::header: return 34;  // .bsec h4: 13px, margins 12/4
        case Kind::pattern:
        case Kind::groove: return 42;  // two lines
        case Kind::sound: return r.small.isNotEmpty() ? 42 : 28;
        case Kind::category:
        case Kind::note:
        case Kind::libRoot:
        case Kind::battleRoot:
        case Kind::libFolder: return 28;
        case Kind::battleActions:
        case Kind::libActions: return 64;
        case Kind::libItem: return r.small.isNotEmpty() ? 42 : 28;
        case Kind::sub: return 26;
    }
    return 28;
}

int Browser::topOf (int row) const
{
    int top = listArea.getY() - static_cast<int> (scroll.getCurrentRangeStart());
    for (int i = 0; i < row; ++i)
        top += rowHeight (rows[static_cast<size_t> (i)]);
    return top;
}

int Browser::rowAt (int y) const
{
    if (! listArea.contains (listArea.getX(), y))
        return -1;
    int top = listArea.getY() - static_cast<int> (scroll.getCurrentRangeStart());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const int h = rowHeight (rows[i]);
        if (y >= top && y < top + h)
            return static_cast<int> (i);
        top += h;
    }
    return -1;
}

void Browser::resized()
{
    auto area = getLocalBounds();
    search.setBounds (area.removeFromTop (52).reduced (10)); // .bh: padding 10, input 32
    nature.setBounds (area.removeFromTop (34).reduced (10, 0).withTrimmedBottom (6));
    scroll.setBounds (area.removeFromRight (8));
    listArea = area.withTrimmedLeft (8);
    int total = 0;
    for (auto& r : rows)
        total += rowHeight (r);
    scroll.setRangeLimits (0, total + 14);
    scroll.setCurrentRange (scroll.getCurrentRangeStart(), listArea.getHeight());
}

void Browser::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    g.setColour (juce::Colour (0xff111418));
    g.drawVerticalLine (getWidth() - 1, 0, static_cast<float> (getHeight()));

    g.saveState();
    g.reduceClipRegion (listArea);
    int top = listArea.getY() - static_cast<int> (scroll.getCurrentRangeStart());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto& r = rows[i];
        const int h = rowHeight (r);
        const auto box = juce::Rectangle<int> (listArea.getX(), top, listArea.getWidth(), h);
        top += h;
        if (box.getBottom() < listArea.getY() || box.getY() > listArea.getBottom())
            continue;
        auto inner = box.reduced (0, 1).toFloat();
        if (r.kind == Kind::header)
        {
            g.setColour (colours::dim);
            g.setFont (font (Face::interSemiBold, 13));
            g.drawText (r.text, box.withTrimmedTop (12).withTrimmedLeft (6), juce::Justification::topLeft, false);
            continue;
        }
        if (r.kind == Kind::sub)
        {
            g.setColour (colours::dim);
            g.setFont (font (Face::interMedium, 12));
            g.drawText (r.text.toUpperCase(), box.withTrimmedLeft (8), juce::Justification::centredLeft, false);
            continue;
        }
        if (r.kind == Kind::libActions || r.kind == Kind::battleActions)
        {
            // Import..., New folder, More (picker.js .lact); the battle's own
            auto b = box.withHeight (34).reduced (6, 4).withTrimmedLeft (8);
            using Buttons = std::vector<std::pair<const char*, int>>;
            for (auto [label, w] : r.kind == Kind::battleActions ? battleButtons() : Buttons { { "Import...", 70 }, { "New folder", 80 }, { "...", 26 } })
            {
                const auto btn = b.removeFromLeft (w).toFloat();
                b.removeFromLeft (5);
                g.setColour (juce::Colour (0xff292e38));
                g.fillRoundedRectangle (btn, 6);
                g.setColour (colours::ink);
                g.setFont (font (Face::interMedium, 12));
                g.drawText (label, btn, juce::Justification::centred, false);
            }
            if (r.kind == Kind::libActions)
            {
                const auto btn = aiButton (box).toFloat();
                g.setColour (juce::Colour (0xff292e38));
                g.fillRoundedRectangle (btn, 6);
                g.setColour (juce::Colour (0xff5fd6bd));
                g.setFont (font (Face::interMedium, 12));
                g.drawText ("Make an AI vocal...", btn, juce::Justification::centred, false);
            }
            continue;
        }
        if (r.kind == Kind::note)
        {
            g.setColour (colours::dim);
            g.setFont (font (Face::interRegular, 13));
            g.drawText (r.text, box.withTrimmedLeft (8), juce::Justification::centredLeft, true);
            continue;
        }
        const bool selected = (r.kind == Kind::sound && static_cast<int> (i) == selectedSound) || (r.kind == Kind::pattern && r.open)
                           || (r.kind == Kind::libItem && libSel.contains (r.id));
        if (selected || static_cast<int> (i) == hover)
        {
            // as Settings' sidebar: the chosen row tinted with its colour, an edge and a bar on the left; a
            // quiet lift under the mouse
            g.setColour (selected ? mix (r.colour, 16, juce::Colour (0xff20242c)) : juce::Colours::white.withAlpha (.045f));
            g.fillRoundedRectangle (inner, 7);
            if (selected)
            {
                g.setColour (r.colour.withAlpha (.45f));
                g.drawRoundedRectangle (inner.reduced (.5f), 7, 1);
                g.setColour (r.colour);
                g.fillRoundedRectangle (inner.withWidth (3).reduced (0, 6), 1.5f);
            }
        }
        auto content = box.withTrimmedLeft (r.kind == Kind::sound && search.getText().trim().isEmpty() ? 30 : 8).withTrimmedRight (8);
        if (r.kind == Kind::libFolder || r.kind == Kind::libItem)
            content.removeFromLeft (r.depth * 13 + (r.kind == Kind::libItem && search.getText().trim().isEmpty() ? 8 : 0));
        if (r.kind == Kind::category || r.kind == Kind::libRoot || r.kind == Kind::battleRoot || r.kind == Kind::libFolder)
        {
            // chevron, rotated when open
            juce::Path chev;
            chev.startNewSubPath (-2, -4);
            chev.lineTo (2, 0);
            chev.lineTo (-2, 4);
            const auto c = content.removeFromLeft (12).getCentre().toFloat();
            chev.applyTransform (juce::AffineTransform::rotation (r.open ? juce::MathConstants<float>::halfPi : 0).translated (c));
            g.setColour (colours::dim);
            g.strokePath (chev, juce::PathStrokeType (2, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            content.removeFromLeft (8);
        }
        if (r.kind == Kind::libRoot || r.kind == Kind::battleRoot || r.kind == Kind::libFolder)
        {
            // a folder (My sounds itself has a star, Beatbattles a trophy)
            const auto ic = content.removeFromLeft (14).withSizeKeepingCentre (14, 12).toFloat();
            g.setColour (r.colour);
            if (r.kind == Kind::libRoot)
            {
                juce::Path star;
                star.addStar (ic.getCentre(), 5, 2.8f, 6.5f, 0);
                g.fillPath (star);
            }
            else if (r.kind == Kind::battleRoot)
            {
                const auto c = ic.getCentre();
                juce::Path cup, ears;
                cup.startNewSubPath (c.x - 4, c.y - 6);
                cup.lineTo (c.x + 4, c.y - 6);
                cup.quadraticTo (c.x + 4, c.y + 1.5f, c.x, c.y + 2);
                cup.quadraticTo (c.x - 4, c.y + 1.5f, c.x - 4, c.y - 6);
                cup.addRectangle (c.x - .8f, c.y + 1, 1.6f, 3);
                cup.addRoundedRectangle (c.x - 3.5f, c.y + 4, 7, 2, .8f);
                ears.addEllipse (c.x - 6.3f, c.y - 5, 4, 4.5f);
                ears.addEllipse (c.x + 2.3f, c.y - 5, 4, 4.5f);
                g.fillPath (cup);
                g.strokePath (ears, juce::PathStrokeType (1.2f));
            }
            else
            {
                juce::Path f;
                f.addRoundedRectangle (ic.getX(), ic.getY() + 2, ic.getWidth(), ic.getHeight() - 2, 1.5f);
                f.addRoundedRectangle (ic.getX(), ic.getY(), ic.getWidth() * .45f, 4, 1.5f);
                g.fillPath (f);
            }
            content.removeFromLeft (8);
        }
        else
        {
            // the coloured dot
            const auto dot = content.removeFromLeft (9).withSizeKeepingCentre (9, 9).toFloat();
            g.setColour (r.colour);
            const auto* s = r.kind == Kind::sound ? model::SoundCatalog::builtIn().find (r.id) : nullptr;
            if (playingShown && r.id == playingId)
                g.fillRect (dot.expanded (1)); // it plays: a stop square
            else if (s != nullptr && s->organic())
            {
                // a leaf for the recorded ones
                const auto b = dot.expanded (1);
                juce::Path leaf;
                leaf.startNewSubPath (b.getBottomLeft());
                leaf.quadraticTo (b.getTopLeft(), b.getTopRight());
                leaf.quadraticTo (b.getBottomRight(), b.getBottomLeft());
                g.fillPath (leaf);
            }
            else
                g.fillEllipse (dot);
            content.removeFromLeft (9);
        }
        if (r.kind == Kind::category || r.kind == Kind::libRoot || r.kind == Kind::battleRoot || r.kind == Kind::libFolder)
        {
            g.setColour (juce::Colour (0xff6f788a));
            g.setFont (font (Face::interRegular, 12));
            g.drawText (r.small, content.removeFromRight (30), juce::Justification::centredRight, false);
            g.setColour (colours::ink);
            g.setFont (font (Face::interRegular, 14));
            g.drawText (r.text, content, juce::Justification::centredLeft, true);
        }
        else if (r.small.isNotEmpty())
        {
            g.setColour (colours::ink);
            g.setFont (font (Face::interRegular, 14));
            g.drawText (r.text, content.withTrimmedTop (4).withHeight (18), juce::Justification::centredLeft, true);
            g.setColour (colours::dim);
            g.setFont (font (Face::interRegular, 13));
            g.drawText (r.small, content.withTrimmedTop (21).withHeight (17), juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour (colours::ink);
            g.setFont (font (Face::interRegular, 14));
            g.drawText (r.text, content, juce::Justification::centredLeft, true);
        }
    }
    g.restoreState();
    if (playingShown)
    {
        const auto b = stopBar();
        g.setColour (juce::Colour (0xf02a303b));
        g.fillRoundedRectangle (b.toFloat(), 8);
        auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&getLookAndFeel());
        const auto acc = lf != nullptr ? lf->accent() : juce::Colour (0xff5fd6bd);
        g.setColour (acc.withAlpha (.7f));
        g.drawRoundedRectangle (b.toFloat().reduced (.5f), 8, 1);
        auto in = b.reduced (10, 0);
        auto stop = in.removeFromRight (52);
        g.setColour (acc);
        g.fillRect (stop.removeFromLeft (10).withSizeKeepingCentre (10, 10));
        g.setFont (font (Face::interSemiBold, 13));
        g.drawText ("Stop", stop.withTrimmedLeft (6), juce::Justification::centredLeft, false);
        g.setColour (colours::ink);
        g.setFont (font (Face::interRegular, 13));
        g.drawText (playingName, in.withTrimmedRight (8), juce::Justification::centredLeft, true);
    }
}

juce::String Browser::hintFor (const Row& r) const
{
    switch (r.kind)
    {
        case Kind::category: return (r.open ? "Close " : "Open ") + r.text + ": " + r.small + " sounds";
        case Kind::sound:
            if (const auto* s = model::SoundCatalog::builtIn().find (r.id); s != nullptr && s->organic())
                return r.text + ": " + s->desc.substring (0, 1).toLowerCase() + s->desc.substring (1) + ". Click to hear it";
            return r.text + ": click to hear it";
        case Kind::pattern: return "Click to edit this pattern, double-click to rename it, right-click for more. Drag it onto the playlist to place it.";
        case Kind::groove: return "Adds this drum groove as a new pattern and sets the tempo";
        case Kind::libRoot: return "My sounds: your own samples. Import audio files or drop them here, make folders. Right-click for more.";
        case Kind::libActions: return "Import audio files (WAV, MP3, OGG, FLAC, M4A), make a folder, back up My sounds, or type words for a voice to say or sing";
        case Kind::battleRoot: return "Beatbattles: the sounds a battle gives you, here until you finish it. Drop a kit (ZIP) on it. Right-click for more.";
        case Kind::battleActions:
            return battle != nullptr && battle->isOn() ? "Kits you download from beat-battle.net come in by themselves. Finish clears them; your song keeps the ones it uses."
                                                       : "Opens beat-battle.net in your browser and waits for the kit you download there";
        case Kind::libFolder:
            if (r.battle)
                return r.text + ": " + r.small + " sounds of this battle. Click to open or close it. Right-click to add, keep or remove them.";
            return r.text + ": " + r.small + " sounds. Click to open or close it, drop audio files on it. Right-click for more.";
        case Kind::libItem: return "Click to hear " + r.text + " (Ctrl-click picks several). Double-click adds it as a sampler channel. Right-click for more.";
        case Kind::header:
        case Kind::note:
        case Kind::sub: break;
    }
    return {};
}

juce::Rectangle<int> Browser::stopBar() const { return listArea.withTop (listArea.getBottom() - 44).reduced (4, 4); }

juce::Rectangle<int> Browser::rowForTest (const juce::String& id) const
{
    int top = listArea.getY() - static_cast<int> (scroll.getCurrentRangeStart());
    for (auto& r : rows)
    {
        const int h = rowHeight (r);
        if (r.id == id)
            return { listArea.getX(), top, listArea.getWidth(), h };
        top += h;
    }
    return {};
}

std::vector<juce::Rectangle<int>> Browser::spotsFor (const juce::String& id, bool reveal)
{
    if (id == "browser-search")
        return { search.getBounds() };
    if (id == "browser-battle")
    {
        int y = 0;
        for (auto& r : rows)
        {
            if (r.kind == Kind::battleRoot)
            {
                if (reveal)
                    scroll.setCurrentRangeStart (std::max (0, y - 40));
                const auto box = juce::Rectangle<int> (listArea.getX(), listArea.getY() + y - static_cast<int> (scroll.getCurrentRangeStart()), listArea.getWidth(), rowHeight (r) + (r.open ? 34 : 0));
                return { box.getIntersection (listArea) };
            }
            y += rowHeight (r);
        }
        return { search.getBounds() };
    }
    if (! id.startsWith ("browser-cat:"))
        return {};
    const auto cat = id.fromFirstOccurrenceOf (":", false, false);
    int top = 0;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (rows[i].kind == Kind::category && rows[i].id == cat)
        {
            int h = rowHeight (rows[i]);
            for (size_t k = i + 1; k < rows.size() && (rows[k].kind == Kind::sound || rows[k].kind == Kind::sub); ++k)
                h += rowHeight (rows[k]);
            if (reveal)
                scroll.setCurrentRangeStart (std::max (0, top - 40));
            const auto r = juce::Rectangle<int> (listArea.getX(), listArea.getY() + top - static_cast<int> (scroll.getCurrentRangeStart()), listArea.getWidth(), h).getIntersection (listArea);
            return r.isEmpty() ? std::vector<juce::Rectangle<int>> { listArea } : std::vector<juce::Rectangle<int>> { r };
        }
        top += rowHeight (rows[i]);
    }
    return { search.getBounds() }; // (a search hides the categories: clear it)
}

void Browser::startedPreview (const Row& r)
{
    playingId = r.id;
    playingName = r.text;
    playingSince = juce::Time::getMillisecondCounter();
    playingShown = false;
    startTimerHz (15);
}

void Browser::timerCallback()
{
    const bool on = isPreviewing && isPreviewing();
    // (a drum hit is over before a stop button would be of use: it only shows for sounds that go on)
    const bool show = on && juce::Time::getMillisecondCounter() - playingSince > 500;
    if (! on)
    {
        stopTimer();
        playingId.clear();
    }
    if (show != playingShown)
    {
        playingShown = show;
        repaint();
    }
}

void Browser::mouseMove (const juce::MouseEvent& e)
{
    if (playingShown && stopBar().contains (e.getPosition()))
    {
        hover = -1;
        if (onHint)
            onHint ("Stop " + playingName + " (Esc)");
        repaint();
        return;
    }
    const int i = rowAt (e.y);
    if (i != hover)
    {
        hover = i;
        repaint();
        if (i >= 0 && onHint)
            if (const auto h = hintFor (rows[static_cast<size_t> (i)]); h.isNotEmpty())
                onHint (h);
    }
}

void Browser::mouseExit (const juce::MouseEvent&)
{
    hover = -1;
    repaint();
}

void Browser::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isMiddleButtonDown())
    {
        panFromY = e.getScreenY();
        panStart = scroll.getCurrentRangeStart();
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        return;
    }
    const auto stopIt = [this]
    {
        if (onStopPreview)
            onStopPreview();
        timerCallback();
    };
    if (playingShown && stopBar().contains (e.getPosition()))
        return stopIt();
    const int i = rowAt (e.y);
    if (i < 0)
        return;
    const auto r = rows[static_cast<size_t> (i)];
    if (playingShown && r.id == playingId && (r.kind == Kind::sound || r.kind == Kind::libItem) && ! e.mods.isPopupMenu() && ! e.mods.isCommandDown())
        return stopIt(); // the row with the stop square
    if (battle != nullptr && r.kind == Kind::battleRoot)
    {
        if (e.mods.isPopupMenu())
            battleMenu ({});
        else
        {
            battle->sounds().setOpen ({}, ! battle->sounds().isOpen ({}));
            rebuild();
        }
        return;
    }
    if (battle != nullptr && r.kind == Kind::battleActions)
    {
        int x = listArea.getX() + 14;
        for (auto [label, w] : battleButtons())
        {
            if (e.x >= x && e.x < x + w)
            {
                const juce::String l (label);
                const auto run = [] (const std::function<void()>& f) { if (f) f(); };
                if (l == "Import...")
                    run (onBattleImport);
                else if (l == "Finish")
                    run (onBattleFinish);
                else if (l != "Add all")
                    run (onBattleStart);
                else if (onBattleAdd)
                    onBattleAdd (battleIds ({}));
                return;
            }
            x += w + 5;
        }
        return;
    }
    if (r.battle && r.kind == Kind::libFolder)
    {
        if (e.mods.isPopupMenu())
            battleMenu (r.id);
        else
        {
            battle->sounds().setOpen (r.id, ! battle->sounds().isOpen (r.id));
            rebuild();
        }
        return;
    }
    if (lib != nullptr && (r.kind == Kind::libRoot || r.kind == Kind::libFolder))
    {
        if (e.mods.isPopupMenu())
            folderMenu (r.id);
        else
        {
            lib->setOpen (r.id, ! lib->isOpen (r.id));
            rebuild();
        }
        return;
    }
    if (lib != nullptr && r.kind == Kind::libActions)
    {
        const int x = e.x - (listArea.getX() + 14);
        if (e.y >= topOf (i) + 32)
        {
            if (x >= 0 && x < 186 && onAiVocal)
                onAiVocal();
        }
        else if (x >= 0 && x < 70)
        {
            if (onLibImport)
                onLibImport ({});
        }
        else if (x >= 75 && x < 155)
            rename (true, lib->newFolder ({}));
        else if (x >= 160 && x < 186)
            folderMenu ({});
        return;
    }
    if (libOf (r) != nullptr && r.kind == Kind::libItem)
    {
        if (e.mods.isPopupMenu())
        {
            if (! libSel.contains (r.id))
                libSel = juce::StringArray (r.id);
            repaint();
            itemMenu (r.id);
            return;
        }
        if (e.mods.isCommandDown())
        {
            if (libSel.contains (r.id))
                libSel.removeString (r.id);
            else
                libSel.add (r.id);
            repaint();
            return;
        }
        libSel = juce::StringArray (r.id);
        repaint();
        if (auto* it = libOf (r)->item (r.id); it != nullptr && onLibPreview)
        {
            onLibPreview (it->sid);
            startedPreview (r);
        }
        return;
    }
    if (r.kind == Kind::category)
    {
        if (open.count (r.id) != 0)
            open.erase (r.id);
        else
            open.insert (r.id);
        rebuild();
        if (onOpenCategoriesChanged)
            onOpenCategoriesChanged();
    }
    else if (r.kind == Kind::sound)
    {
        selectedSound = i;
        repaint();
        if (onPreview)
            onPreview (r.id);
        startedPreview (r);
    }
    else if (r.kind == Kind::pattern)
    {
        if (e.mods.isPopupMenu() && onPatternMenu)
            onPatternMenu (r.id);
        else if (onSelectPattern)
            onSelectPattern (r.id);
    }
    else if (r.kind == Kind::groove)
    {
        if (onGroove)
            onGroove (r.id.getIntValue());
    }
}

void Browser::mouseDrag (const juce::MouseEvent& e)
{
    if (panFromY >= 0)
    {
        scroll.setCurrentRangeStart (panStart - (e.getScreenY() - panFromY)); // (the list repaints when it moves)
        return;
    }
    // drag a sound onto the channel rack or a channel (text/bb-snd), sounds from My sounds onto the rack,
    // a channel or the sampler (text/bb-lib), or a pattern onto the playlist (text/bb-pat)
    if (e.getDistanceFromDragStart() < 6 || e.mods.isPopupMenu())
        return;
    auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this);
    if (dc == nullptr || dc->isDragAndDropActive())
        return;
    const int i = rowAt (e.getMouseDownY());
    if (i < 0)
        return;
    const auto& r = rows[static_cast<size_t> (i)];
    juce::String desc, label = r.text;
    if (r.kind == Kind::sound)
        desc = "snd:" + r.id;
    else if (r.kind == Kind::pattern)
        desc = "pat:" + r.id;
    else if (r.kind == Kind::libItem && lib != nullptr)
    {
        if (! libSel.contains (r.id))
            libSel = juce::StringArray (r.id);
        desc = "lib:" + libSel.joinIntoString (",");
        if (libSel.size() > 1)
            label = juce::String (libSel.size()) + " sounds";
    }
    if (desc.isEmpty())
        return;
    // a small pill with the name under the pointer
    const auto f = font (Face::interMedium, 12);
    const int w = juce::GlyphArrangement::getStringWidthInt (f, label) + 22;
    juce::Image img (juce::Image::ARGB, w, 22, true);
    {
        juce::Graphics g (img);
        g.setColour (juce::Colour (0xee262b34));
        g.fillRoundedRectangle (0, 0, static_cast<float> (w), 22, 6);
        g.setColour (r.colour.isTransparent() ? colours::ink : r.colour);
        g.fillEllipse (7, 8, 6, 6);
        g.setColour (colours::ink);
        g.setFont (f);
        g.drawText (label, 17, 0, w - 19, 22, juce::Justification::centredLeft, true);
    }
    const juce::Point<int> offset (-8, -11);
    dc->startDragging (desc, this, juce::ScaledImage (img), true, &offset);
}

void Browser::mouseUp (const juce::MouseEvent&)
{
    if (panFromY >= 0)
    {
        panFromY = -1;
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }
}

void Browser::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int i = rowAt (e.y);
    if (i < 0)
        return;
    const auto r = rows[static_cast<size_t> (i)];
    if (r.kind == Kind::libItem && libOf (r) != nullptr)
    {
        if (auto* it = libOf (r)->item (r.id); it != nullptr && onAddSampler)
            onAddSampler (it->sid, it->name);
    }
    else if (r.kind == Kind::pattern && onRenamePattern)
        onRenamePattern (r.id);
}

void Browser::rename (bool isFolder, const juce::String& id)
{
    const auto* f = isFolder ? lib->folder (id) : nullptr;
    const auto* it = isFolder ? nullptr : lib->item (id);
    if (f == nullptr && it == nullptr)
        return;
    auto* w = new juce::AlertWindow (isFolder ? "Rename folder" : "Rename sound", {}, juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", f != nullptr ? f->name : it->name);
    w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<Browser> self (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([self, w, isFolder, id] (int result)
    {
        if (self == nullptr || result != 1)
            return;
        const auto name = w->getTextEditorContents ("name");
        if (isFolder)
            self->lib->renameFolder (id, name);
        else
            self->lib->renameItem (id, name);
        self->rebuild();
    }), true);
}

void Browser::itemMenu (const juce::String& id)
{
    juce::StringArray ids = libSel.contains (id) ? libSel : juce::StringArray (id);
    if (battle != nullptr && battle->sounds().item (id) != nullptr)
    {
        for (int i = ids.size(); --i >= 0;)
            if (battle->sounds().item (ids[i]) == nullptr)
                ids.remove (i); // (picked in My sounds)
        const auto many = ids.size() > 1;
        juce::PopupMenu bm;
        bm.addSectionHeader (many ? juce::String (ids.size()) + " battle sounds" : battle->sounds().item (id)->name);
        bm.addItem (many ? "Add " + juce::String (ids.size()) + " sampler channels" : juce::String ("Add to the channel rack"), [this, ids] { if (onBattleAdd) onBattleAdd (ids); });
        bm.addItem ("Keep in My sounds", [this, ids] { if (onBattleKeep) onBattleKeep (ids); });
        bm.addSeparator();
        bm.addItem ("Remove", [this, ids]
        {
            const auto n = battle->sounds().deleteItems (ids).size();
            libSel.clear();
            if (onToast)
                onToast (n == 1 ? juce::String ("Sound removed") : juce::String (n) + " sounds removed", [this] { battle->sounds().undo(); });
        });
        bm.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
        return;
    }
    for (int i = ids.size(); --i >= 0;)
        if (lib->item (ids[i]) == nullptr)
            ids.remove (i); // (picked in the battle's)
    const auto* one = ids.size() == 1 ? lib->item (ids[0]) : nullptr;
    juce::PopupMenu m;
    m.addSectionHeader (one != nullptr ? one->name : juce::String (ids.size()) + " sounds");
    m.addItem (ids.size() > 1 ? "Add " + juce::String (ids.size()) + " sampler channels" : juce::String ("Add to the channel rack"), [this, ids]
    {
        for (auto& x : ids)
            if (auto* it = lib->item (x); it != nullptr && onAddSampler)
                onAddSampler (it->sid, it->name);
    });
    m.addSeparator();
    if (one != nullptr)
        m.addItem ("Rename...", [this, x = one->id] { rename (false, x); });
    juce::PopupMenu move;
    move.addItem ("My sounds", [this, ids] { lib->moveItems (ids, {}); rebuild(); });
    std::function<void (const juce::String&, int)> add = [&] (const juce::String& parent, int depth)
    {
        for (auto* f : lib->folders (parent))
        {
            move.addItem (juce::String::repeatedString ("   ", depth) + f->name, [this, ids, fid = f->id] { lib->moveItems (ids, fid); rebuild(); });
            add (f->id, depth + 1);
        }
    };
    add ({}, 1);
    m.addSubMenu ("Move to", move);
    m.addSeparator();
    m.addItem (ids.size() > 1 ? "Delete " + juce::String (ids.size()) + " sounds" : juce::String ("Delete"), [this, ids]
    {
        const auto n = lib->deleteItems (ids).size();
        libSel.clear();
        rebuild();
        if (onToast)
            onToast (n == 1 ? juce::String ("Sound deleted") : juce::String (n) + " sounds deleted", [this] { lib->undo(); rebuild(); });
    });
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void Browser::folderMenu (const juce::String& id)
{
    juce::PopupMenu m;
    if (id.isEmpty())
    {
        m.addSectionHeader ("My sounds");
        m.addItem ("Import sounds...", [this] { if (onLibImport) onLibImport ({}); });
        m.addItem ("Make an AI vocal...", [this] { if (onAiVocal) onAiVocal(); });
        m.addItem ("New folder", [this] { rename (true, lib->newFolder ({})); rebuild(); });
        m.addSeparator();
        m.addItem ("Back up My sounds to a file...", lib->count ({}) > 0, false, [this] { if (onLibBackup) onLibBackup(); });
        m.addItem ("Add sounds from a backup file...", [this] { if (onLibRestore) onLibRestore(); });
        m.addSeparator();
        m.addItem ("Open every folder", [this]
        {
            lib->setOpen ({}, true);
            for (auto& f : lib->allFolders())
                lib->setOpen (f.id, true);
            rebuild();
        });
        m.addItem ("Close every folder", [this]
        {
            for (auto& f : lib->allFolders())
                lib->setOpen (f.id, false);
            rebuild();
        });
    }
    else if (const auto* f = lib->folder (id))
    {
        const int n = lib->count (id);
        m.addSectionHeader (f->name);
        m.addItem ("Import sounds here...", [this, id] { if (onLibImport) onLibImport (id); });
        m.addItem ("New folder inside", [this, id] { rename (true, lib->newFolder (id)); rebuild(); });
        m.addItem ("Rename...", [this, id] { rename (true, id); });
        if (n > 0)
            m.addItem ("Add its " + juce::String (n) + (n == 1 ? " sound" : " sounds") + " to the channel rack", [this, id]
            {
                int k = 0;
                std::function<void (const juce::String&)> addAll = [&] (const juce::String& fid)
                {
                    for (auto* it : lib->items (fid))
                        if (k++ < 32 && onAddSampler)
                            onAddSampler (it->sid, it->name);
                    for (auto* sub : lib->folders (fid))
                        addAll (sub->id);
                };
                addAll (id);
            });
        m.addSeparator();
        m.addItem (n > 0 ? "Delete the folder and its " + juce::String (n) + (n == 1 ? " sound" : " sounds") : juce::String ("Delete the folder"), [this, id, name = f->name]
        {
            lib->deleteFolder (id);
            rebuild();
            if (onToast)
                onToast (name + " deleted", [this] { lib->undo(); rebuild(); });
        });
    }
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void Browser::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    scroll.setCurrentRangeStart (scroll.getCurrentRangeStart() - w.deltaY * 120);
    repaint();
}
} // namespace bb::ui
