#include "ui/FreePluginsWindow.h"

#include "model/JsValue.h"
#include "platform/SaveLater.h"
#include "ui/Theme.h"

namespace bb::ui
{


// ---- the installer ----

PluginInstaller::PluginInstaller (juce::File f, juce::File n) : folder (std::move (f)), noteFile (std::move (n)) {}

PluginInstaller::~PluginInstaller()
{
    quitting = true;
    stop = true;
    if (worker.joinable())
        worker.join();
    cancelPendingUpdate();
}

void PluginInstaller::install (const model::FreePlugin& p)
{
    if (! p.canInstall())
        return;
    {
        const std::scoped_lock g (lock);
        if (std::any_of (queue.begin(), queue.end(), [&p] (auto& q) { return q.id == p.id; }))
            return;
        failed.erase (p.id);
        queue.push_back (p);
        if (running)
        {
            triggerAsyncUpdate();
            return;
        }
        running = true;
    }
    if (worker.joinable())
        worker.join();
    stop = false;
    worker = std::thread ([this] { run(); });
    triggerAsyncUpdate();
}

void PluginInstaller::cancel (const juce::String& id)
{
    const std::scoped_lock g (lock);
    if (queue.empty())
        return;
    if (queue.front().id == id)
        stop = true;
    else
        queue.erase (std::remove_if (queue.begin() + 1, queue.end(), [&id] (auto& q) { return q.id == id; }), queue.end());
    triggerAsyncUpdate();
}

void PluginInstaller::run()
{
    for (;;)
    {
        model::FreePlugin p;
        {
            const std::scoped_lock g (lock);
            if (queue.empty() || quitting)
            {
                running = false;
                return;
            }
            p = queue.front();
            progress = 0;
            stop = quitting.load();
        }
        juce::Array<juce::File> got;
        int shown = -1;
        const auto r = io::installPlugin ({ p.url, p.sha256, p.bytes }, folder, stop, [this, &shown] (double x, bool)
        {
            {
                const std::scoped_lock g (lock);
                progress = x;
            }
            if (const int pc = juce::roundToInt (x * 100); pc != shown)
            {
                shown = pc;
                triggerAsyncUpdate();
            }
        }, got);
        if (r.wasOk())
        {
            auto all = notes();
            juce::Array<juce::var> names;
            for (auto& f : got)
                names.add (f.getFileName());
            js::set (all, p.id, js::obj ({ { "version", p.version }, { "files", names } }));
            noteFile.getParentDirectory().createDirectory();
            platform::saveLater (noteFile, juce::JSON::toString (all));
        }
        const std::scoped_lock g (lock);
        if (r.wasOk())
            finished.add (p.name);
        else if (! stop)
            failed[p.id] = r.getErrorMessage();
        queue.pop_front();
        triggerAsyncUpdate();
    }
}

void PluginInstaller::handleAsyncUpdate()
{
    juce::StringArray done;
    {
        const std::scoped_lock g (lock);
        done.swapWith (finished);
    }
    if (onInstalled)
        for (auto& n : done)
            onInstalled (n);
    if (onChange)
        onChange();
}

juce::var PluginInstaller::notes() const
{
    platform::finishSaves();
    const auto v = juce::JSON::parse (noteFile.loadFileAsString());
    return v.isObject() ? v : js::obj ({});
}

bool PluginInstaller::installedHere (const juce::String& id) const
{
    const auto list = js::get (js::get (notes(), id), "files"); // (kept while its array is read)
    auto* files = list.getArray();
    return files != nullptr && ! files->isEmpty() && std::all_of (files->begin(), files->end(), [this] (auto& f) { return folder.getChildFile (f.toString()).exists(); });
}

juce::String PluginInstaller::versionHere (const juce::String& id) const { return installedHere (id) ? js::get (js::get (notes(), id), "version").toString() : juce::String(); }

juce::Result PluginInstaller::remove (const juce::String& id)
{
    auto all = notes();
    auto* files = js::get (js::get (all, id), "files").getArray();
    if (files == nullptr)
        return juce::Result::fail ("Beatbench didn't install this one: remove it in Windows' settings, Apps.");
    for (auto& f : *files)
    {
        const auto x = folder.getChildFile (f.toString());
        if (x.exists() && x.isAChildOf (folder) && ! x.moveToTrash())
            return juce::Result::fail (x.getFileNameWithoutExtension() + " is in use. Close the programs that use it, then try again.");
    }
    if (auto* o = all.getDynamicObject())
        o->removeProperty (id);
    platform::saveLater (noteFile, juce::JSON::toString (all));
    return juce::Result::ok();
}

juce::String PluginInstaller::state (const juce::String& id) const
{
    const std::scoped_lock g (lock);
    for (size_t i = 0; i < queue.size(); ++i)
        if (queue[i].id == id)
            return i > 0 ? juce::String ("Waiting...") : "Downloading " + juce::String (juce::roundToInt (progress * 100)) + "%";
    return {};
}

juce::String PluginInstaller::failure (const juce::String& id) const
{
    const std::scoped_lock g (lock);
    const auto it = failed.find (id);
    return it == failed.end() ? juce::String() : it->second;
}

// ---- the window ----

namespace
{
const juce::Colour mint { 0xff5fd6bd };

juce::Colour kindColour (const juce::String& k)
{
    static const juce::StringArray play { "synth", "sampler", "drums", "keys", "bass", "guitar", "orchestral", "ethnic", "texture" }, mix { "eq", "compressor", "limiter", "stereo", "transient", "sidechain", "meter", "utility" },
        space { "reverb", "delay", "modulation" };
    return play.contains (k) ? juce::Colour (0xffffb35c) : mix.contains (k) ? juce::Colour (0xff6fb7ff) : space.contains (k) ? juce::Colour (0xffb99cff) : colours::coral;
}

void pill (juce::Graphics& g, const juce::String& text, int right, int cy, juce::Colour c, int& width)
{
    g.setFont (font (Face::interMedium, 11.5f));
    width = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), text) + 16;
    const juce::Rectangle<int> r (right - width, cy - 9, width, 18);
    g.setColour (c.withAlpha (.16f));
    g.fillRoundedRectangle (r.toFloat(), 9);
    g.setColour (c);
    g.drawText (text, r, juce::Justification::centred, false);
}

class FreePluginsView final : public juce::Component, private juce::Timer
{
public:
    FreePluginsView (FreePluginsHost h) : host (std::move (h)), lib (model::FreePlugins::builtIn())
    {
        search.setTextToShowWhenEmpty ("Search " + juce::String (static_cast<int> (lib.all().size())) + " free plug-ins: a name, a sound, a use...", colours::dim);
        search.setFont (font (Face::interRegular, 14));
        search.setIndents (10, 7);
        search.setTitle ("Search the free plug-ins");
        search.onTextChange = [this]
        {
            if (search.getText().trim().isNotEmpty() && setsModel.chosen != 0)
                setList.selectRow (0); // (a search looks in all of them)
            fill();
        };
        search.onEscapeKey = [this] { search.clear(); fill(); };
        kindBox.addItem ("Every kind", 1);
        for (int i = 0; i < lib.kinds().size(); ++i)
            kindBox.addItem (model::FreePlugins::kindTitle (lib.kinds()[i]), i + 2);
        kindBox.setSelectedId (1, juce::dontSendNotification);
        kindBox.setTitle ("Kind of plug-in");
        showBox.addItem ("All of them", 1);
        showBox.addItem ("No sign-up needed", 2);
        showBox.addItem ("Installs from here", 3);
        showBox.addItem ("On this PC", 4);
        showBox.setSelectedId (1, juce::dontSendNotification);
        showBox.setTitle ("Which plug-ins to show");
        kindBox.onChange = showBox.onChange = [this] { fill(); };
        setsModel.owner = this;
        rowsModel.owner = this;
        setList.setModel (&setsModel);
        setList.setRowHeight (28);
        list.setModel (&rowsModel);
        list.setRowHeight (52);
        for (auto* l : { &setList, &list })
            l->setColour (juce::ListBox::backgroundColourId, colours::bg0);
        page.onClick = [this] { if (auto* p = now()) juce::URL (p->page).launchInDefaultBrowser(); };
        install.onClick = [this]
        {
            auto* p = now();
            if (p == nullptr || host.installer == nullptr)
                return;
            if (host.installer->state (p->id).isNotEmpty())
                host.installer->cancel (p->id);
            else
                host.installer->install (*p);
            changed();
        };
        add.onClick = [this]
        {
            if (auto* p = now(); p != nullptr && here.count (p->id) != 0 && host.add)
                host.add (here[p->id].createIdentifierString(), here[p->id].isInstrument);
        };
        remove.onClick = [this]
        {
            if (auto* p = now(); p != nullptr && host.installer != nullptr)
            {
                const auto r = host.installer->remove (p->id);
                said = r.wasOk() ? p->name + " is in the Recycle Bin." : r.getErrorMessage();
                if (r.wasOk() && host.rescan)
                    host.rescan();
                changed();
            }
        };
        scan.onClick = [this] { if (host.rescan) host.rescan(); changed(); };
        scan.setTooltip ("Installed something from its maker's page? This finds it.");
        page.setTooltip ("Opens the maker's page in your web browser, where you download it");
        for (auto* c : std::initializer_list<juce::Component*> { &search, &kindBox, &showBox, &setList, &list, &page, &install, &add, &remove, &scan })
            addAndMakeVisible (c);
        findInstalled();
        setSize (1060, 700);
        setList.selectRow (1);
        startTimer (500);
    }
    ~FreePluginsView() override
    {
        setList.setModel (nullptr);
        list.setModel (nullptr);
    }

    void go (const juce::String& setId, const juce::String& words)
    {
        for (size_t i = 0; i < lib.sets().size(); ++i)
            if (lib.sets()[i].id == setId)
            {
                search.clear();
                setList.selectRow (static_cast<int> (i) + 1);
            }
        if (words.isNotEmpty())
        {
            setList.selectRow (0);
            search.setText (words);
        }
    }
    void choose (const juce::String& id)
    {
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].first->id == id)
                list.selectRow (static_cast<int> (i));
    }

private:
    struct SetsModel final : juce::ListBoxModel
    {
        FreePluginsView* owner = nullptr;
        int chosen = 0;
        int getNumRows() override { return static_cast<int> (owner->lib.sets().size()) + 1; }
        juce::String getNameForRow (int r) override { return title (r); }
        juce::String title (int r) const { return r <= 0 ? juce::String ("All free plug-ins") : r < static_cast<int> (owner->lib.sets().size()) + 1 ? owner->lib.sets()[static_cast<size_t> (r - 1)].title : juce::String(); }
        void paintListBoxItem (int r, juce::Graphics& g, int w, int h, bool on) override
        {
            if (on)
            {
                g.setColour (mint.withAlpha (.2f));
                g.fillRoundedRectangle (juce::Rectangle<int> (4, 1, w - 8, h - 2).toFloat(), 6);
            }
            g.setColour (on ? colours::ink : colours::ink.withAlpha (.85f));
            g.setFont (font (on ? Face::interSemiBold : Face::interRegular, 13.5f));
            g.drawText (title (r), 14, 0, w - 20, h, juce::Justification::centredLeft, true);
        }
        void selectedRowsChanged (int r) override
        {
            if (r < 0)
                return;
            chosen = r;
            if (r > 0 && owner->search.getText().isNotEmpty())
                owner->search.setText ({}, false);
            owner->fill();
        }
    };
    struct RowsModel final : juce::ListBoxModel
    {
        FreePluginsView* owner = nullptr;
        int getNumRows() override { return static_cast<int> (owner->rows.size()); }
        juce::String getNameForRow (int r) override { return r >= 0 && r < getNumRows() ? owner->rows[static_cast<size_t> (r)].first->name : juce::String(); }
        void paintListBoxItem (int r, juce::Graphics& g, int w, int h, bool on) override
        {
            if (r < 0 || r >= getNumRows())
                return;
            const auto& [p, why] = owner->rows[static_cast<size_t> (r)];
            if (on)
            {
                g.setColour (mint.withAlpha (.16f));
                g.fillRoundedRectangle (juce::Rectangle<int> (4, 1, w - 8, h - 2).toFloat(), 7);
            }
            const auto c = kindColour (p->kind);
            g.setColour (c);
            g.fillRoundedRectangle (10, 11, 4, static_cast<float> (h - 22), 2);
            int pw = 0, right = w - 12;
            const auto st = owner->host.installer != nullptr ? owner->host.installer->state (p->id) : juce::String();
            if (st.isNotEmpty())
                pill (g, st, right, 16, colours::sun, pw);
            else if (owner->here.count (p->id) != 0 || owner->ours.contains (p->id))
                pill (g, "On this PC", right, 16, mint, pw);
            else if (p->canInstall())
                pill (g, "Installs from here", right, 16, mint.withMultipliedSaturation (.6f), pw);
            right -= pw + (pw > 0 ? 8 : 0);
            int kw = 0;
            pill (g, model::FreePlugins::kindTitle (p->kind), right, 16, c, kw);
            right -= kw + 10;
            const auto nameFont = font (Face::interSemiBold, 14);
            const int nw = std::min (juce::GlyphArrangement::getStringWidthInt (nameFont, p->name) + 8, right - 24);
            g.setColour (colours::ink);
            g.setFont (nameFont);
            g.drawText (p->name, 24, 6, nw, 20, juce::Justification::centredLeft, true);
            g.setColour (colours::dim);
            g.setFont (font (Face::interRegular, 12.5f));
            if (right - 24 - nw > 40)
                g.drawText (p->maker, 24 + nw, 7, right - 24 - nw, 20, juce::Justification::centredLeft, true);
            g.setColour (why.isNotEmpty() ? colours::ink.withAlpha (.82f) : colours::dim);
            g.setFont (font (Face::interRegular, 13));
            g.drawText (why.isNotEmpty() ? why : p->what, 24, 27, w - 36, 19, juce::Justification::centredLeft, true);
        }
        void selectedRowsChanged (int) override { owner->said.clear(); owner->changed(); }
        void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override
        {
            if (owner->add.isVisible() && owner->add.isEnabled())
                owner->add.triggerClick();
        }
    };

    const model::FreePlugin* now() const
    {
        const int r = list.getSelectedRow();
        return r >= 0 && r < static_cast<int> (rows.size()) ? rows[static_cast<size_t> (r)].first : nullptr;
    }
    const model::PluginSet* chosenSet() const { return setsModel.chosen > 0 ? &lib.sets()[static_cast<size_t> (setsModel.chosen - 1)] : nullptr; }

    void findInstalled()
    {
        here.clear();
        if (host.catalog == nullptr)
            return;
        auto got = host.catalog->instruments();
        for (auto& d : host.catalog->effects())
            got.push_back (d);
        known = static_cast<int> (got.size());
        for (auto& p : lib.all())
            for (auto& d : got)
                if (p.isCalled (d.name, d.manufacturerName))
                {
                    here[p.id] = d;
                    break;
                }
    }

    void fill()
    {
        const auto* was = now();
        rows.clear();
        const auto kind = kindBox.getSelectedId() > 1 ? lib.kinds()[kindBox.getSelectedId() - 2] : juce::String();
        const int show = showBox.getSelectedId();
        const auto fits = [&] (const model::FreePlugin& p)
        {
            return (kind.isEmpty() || p.kind == kind) && (show != 2 || p.account == "none") && (show != 3 || p.canInstall()) && (show != 4 || here.count (p.id) != 0);
        };
        const auto* s = chosenSet();
        picked = 0;
        if (s != nullptr)
        {
            for (auto& k : s->picks)
                if (auto* p = lib.find (k.id); p != nullptr && fits (*p))
                    rows.emplace_back (p, k.why);
            picked = static_cast<int> (rows.size());
        }
        // a genre: the picks, then the others that suit it; everything else: what matches the search
        if (s == nullptr || s->genre.isNotEmpty())
            for (auto* p : lib.search (s == nullptr ? search.getText() : juce::String(), kind, s != nullptr ? s->genre : juce::String()))
                if (fits (*p) && (s == nullptr || (p->genres.contains (s->genre) && std::none_of (rows.begin(), rows.end(), [p] (auto& r) { return r.first == p; }))))
                    rows.emplace_back (p, juce::String());
        list.updateContent();
        int at = 0;
        for (size_t i = 0; i < rows.size() && was != nullptr && s == nullptr; ++i)
            if (rows[i].first == was)
                at = static_cast<int> (i);
        list.deselectAllRows();
        list.selectRow (at);
        if (at == 0)
            list.getVerticalScrollBar().setCurrentRangeStart (0);
        list.repaint();
        changed();
    }

    void changed()
    {
        const auto* p = now();
        const bool mine = p != nullptr && here.count (p->id) != 0, byUs = p != nullptr && host.installer != nullptr && host.installer->installedHere (p->id);
        const auto st = p != nullptr && host.installer != nullptr ? host.installer->state (p->id) : juce::String();
        ours.clear();
        if (host.installer != nullptr)
            for (auto& [x, why] : rows)
                if (x->canInstall() && host.installer->installedHere (x->id))
                    ours.add (x->id);
        page.setVisible (p != nullptr);
        page.setButtonText (p != nullptr && p->canInstall() ? "Maker's page" : "Get it (maker's page)");
        install.setVisible (p != nullptr && p->canInstall() && ((! mine && ! byUs) || st.isNotEmpty()));
        if (p != nullptr)
            install.setButtonText (st.isEmpty() ? "Install (" + juce::File::descriptionOfSizeInBytes (p->bytes) + ")" : st + "  -  Stop");
        add.setVisible (mine);
        add.setButtonText (mine && here[p->id].isInstrument ? "Add to the song" : "Put it on a channel...");
        remove.setVisible (byUs && st.isEmpty());
        resized();
        repaint();
        list.repaint();
    }

    void timerCallback() override
    {
        // what a scan found, or how a download goes
        const bool scanningNow = host.scanning && host.scanning();
        scan.setEnabled (! scanningNow);
        scan.setButtonText (scanningNow ? "Looking..." : "Look for new plug-ins");
        if (wasScanning && ! scanningNow)
        {
            findInstalled();
            showBox.getSelectedId() == 4 ? fill() : changed();
        }
        wasScanning = scanningNow;
        if (const auto* p = now(); p != nullptr && host.installer != nullptr)
            if (const auto t = host.installer->state (p->id) + host.installer->failure (p->id) + (host.installer->installedHere (p->id) ? "i" : ""); t != lastState)
            {
                lastState = t;
                changed();
            }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::bg1);
        const auto* s = chosenSet();
        auto h = head;
        g.setColour (colours::ink);
        g.setFont (font (Face::groteskBold, 19));
        g.drawText (s != nullptr ? s->title : juce::String ("All free plug-ins"), h.removeFromTop (26), juce::Justification::centredLeft, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 13));
        juce::String t = s == nullptr ? juce::String (static_cast<int> (rows.size())) + (rows.size() == 1 ? " plug-in" : " plug-ins") : s->what;
        if (s != nullptr && t.isEmpty())
            t = juce::String (picked) + " picks for " + s->title + (static_cast<int> (rows.size()) > picked ? ", then " + juce::String (static_cast<int> (rows.size()) - picked) + " more that suit it" : juce::String());
        g.drawText (t, h, juce::Justification::centredLeft, true);
        if (rows.empty())
            drawEmptyHint (g, list.getBounds(), "Nothing like that here. Try another word, or fewer filters.");
        drawCard (g, side);
        if (const auto* p = now())
        {
            auto r = side.reduced (16, 14).withBottom (buttonsTop - 8);
            const auto text = [&g, &r] (const juce::String& x, const juce::Font& f, juce::Colour c, int gap)
            {
                if (x.isEmpty() || r.getHeight() < 16)
                    return;
                juce::AttributedString a (x);
                a.setFont (f);
                a.setColour (c);
                a.setLineSpacing (2);
                juce::TextLayout l;
                l.createLayout (a, static_cast<float> (r.getWidth()));
                l.draw (g, r.toFloat());
                r.removeFromTop (juce::roundToInt (std::ceil (l.getHeight())) + gap);
            };
            const auto label = [&text, &r] (const juce::String& x) { if (r.getHeight() < 40) r.setHeight (0); /* (no heading without its text) */ text (x, font (Face::interSemiBold, 12), mint, 2); };
            const auto body = font (Face::interRegular, 13.5f);
            text (p->name, font (Face::groteskBold, 20), colours::ink, 0);
            text ("by " + p->maker + (p->license.isNotEmpty() ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "open source (" + p->license + ")" : juce::String()), font (Face::interRegular, 12.5f), colours::dim, 10);
            text (p->what, body, colours::ink, 10);
            if (const int row = list.getSelectedRow(); s != nullptr && row >= 0 && rows[static_cast<size_t> (row)].second.isNotEmpty())
            {
                label (s->genre.isNotEmpty() ? "Why for " + s->title : juce::String ("Why it's here"));
                text (rows[static_cast<size_t> (row)].second, body, colours::ink, 10);
            }
            label ("Good for");
            text (p->uses.joinIntoString (", "), body, colours::ink, 10);
            label ("Suits");
            text (p->genres.contains ("all") ? juce::String ("every genre") : p->genres.joinIntoString (", "), body, colours::ink, 10);
            label ("To get it");
            text (p->canInstall() ? "Beatbench downloads version " + p->version + " from the project's own page, checks it and installs it." : "From the maker's page. " + p->accountText() + ".", body, colours::ink, 10);
            if (p->note.isNotEmpty())
            {
                label ("Good to know");
                text (p->note, body, colours::ink, 10);
            }
            const auto bad = host.installer != nullptr ? host.installer->failure (p->id) : juce::String();
            text (said.isNotEmpty() ? said : bad, body, bad.isNotEmpty() ? colours::coral : colours::dim, 0);
        }
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 12));
        g.drawFittedText ("The plug-ins are free and belong to their makers. Checked in December 2026; the maker's page always has the last word.", foot, juce::Justification::centredLeft, 2, 1.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        auto top = r.removeFromTop (34);
        showBox.setBounds (top.removeFromRight (170));
        top.removeFromRight (8);
        kindBox.setBounds (top.removeFromRight (170));
        top.removeFromRight (8);
        search.setBounds (top);
        r.removeFromTop (12);
        auto bottom = r.removeFromBottom (30);
        scan.setBounds (bottom.removeFromRight (180));
        bottom.removeFromRight (12);
        foot = bottom;
        r.removeFromBottom (10);
        setList.setBounds (r.removeFromLeft (std::clamp (getWidth() / 5, 150, 210)));
        r.removeFromLeft (12);
        side = r.removeFromRight (std::clamp (getWidth() * 29 / 100, 230, 340));
        r.removeFromRight (12);
        head = r.removeFromTop (48);
        r.removeFromTop (6);
        list.setBounds (r);
        auto b = side.reduced (14);
        for (auto* x : { &page, &remove, &install, &add }) // from the bottom up: the main one on top
            if (x->isVisible())
            {
                x->setBounds (b.removeFromBottom (32));
                b.removeFromBottom (6);
            }
        buttonsTop = b.getBottom();
    }

    FreePluginsHost host;
    const model::FreePlugins& lib;
    std::vector<std::pair<const model::FreePlugin*, juce::String>> rows; // and why, for a pick
    std::map<juce::String, juce::PluginDescription> here;                // library id -> what the scan found
    int known = 0, picked = 0, buttonsTop = 0;
    bool wasScanning = false;
    juce::String said, lastState;
    juce::StringArray ours; // installed by Beatbench
    juce::Rectangle<int> head, side, foot;
    SetsModel setsModel;
    RowsModel rowsModel;
    juce::TextEditor search;
    juce::ComboBox kindBox, showBox;
    juce::ListBox setList, list;
    juce::TextButton page, install, add, remove { "Remove" }, scan { "Look for new plug-ins" };
};

juce::Component::SafePointer<juce::DialogWindow> openWindow;
} // namespace

juce::Component* showFreePlugins (juce::Component* parent, const FreePluginsHost& host, const juce::String& set, const juce::String& search)
{
    if (openWindow == nullptr)
    {
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (new FreePluginsView (host));
        o.dialogTitle = "Free plug-ins";
        o.dialogBackgroundColour = colours::bg1;
        o.componentToCentreAround = parent;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = true;
        openWindow = o.launchAsync();
        if (openWindow != nullptr)
            openWindow->setResizeLimits (760, 480, 4000, 3000);
    }
    if (openWindow == nullptr)
        return nullptr;
    openWindow->toFront (true);
    if (auto* v = dynamic_cast<FreePluginsView*> (openWindow->getContentComponent()))
    {
        v->go (set, search);
        return v;
    }
    return nullptr;
}
} // namespace bb::ui
