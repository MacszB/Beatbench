#include "model/SoundLibrary.h"

#include "platform/SaveLater.h"
#include <set>

namespace bb::model
{
namespace
{
bool natLess (const juce::String& a, const juce::String& b) { return a.compareNatural (b, false) < 0; }
} // namespace

SoundLibrary::SoundLibrary (juce::File f) { load (std::move (f)); }

juce::String SoundLibrary::newId (const char* prefix)
{
    static juce::Random r;
    return juce::String (prefix) + juce::String::toHexString (juce::Time::currentTimeMillis()).getLastCharacters (6) + juce::String::toHexString (r.nextInt()).getLastCharacters (4);
}

void SoundLibrary::load (juce::File f)
{
    file = std::move (f);
    platform::finishSaves();
    const auto d = juce::JSON::parse (file);
    fromVar (d);
    open.clear();
    if (auto* a = d.getProperty ("open", {}).getArray())
        for (auto& x : *a)
            open.add (x.toString());
}

juce::var SoundLibrary::toVar() const
{
    juce::Array<juce::var> fs, is;
    for (auto& f : L.folders)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", f.id);
        o->setProperty ("name", f.name);
        o->setProperty ("parent", f.parent.isEmpty() ? juce::var() : juce::var (f.parent));
        fs.add (juce::var (o));
    }
    for (auto& i : L.items)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", i.id);
        o->setProperty ("sid", i.sid);
        o->setProperty ("name", i.name);
        o->setProperty ("folder", i.folder.isEmpty() ? juce::var() : juce::var (i.folder));
        o->setProperty ("dur", i.dur);
        o->setProperty ("chs", i.chs);
        o->setProperty ("at", i.at);
        if (i.root >= 0)
            o->setProperty ("root", i.root);
        is.add (juce::var (o));
    }
    auto* o = new juce::DynamicObject();
    o->setProperty ("folders", fs);
    o->setProperty ("items", is);
    return juce::var (o);
}

void SoundLibrary::fromVar (const juce::var& d)
{
    L = {};
    const auto str = [] (const juce::var& v) { return v.isVoid() || v.isUndefined() ? juce::String() : v.toString(); };
    if (auto* fs = d.getProperty ("folders", {}).getArray())
        for (auto& f : *fs)
            L.folders.push_back ({ str (f.getProperty ("id", {})), str (f.getProperty ("name", "Folder")), str (f.getProperty ("parent", {})) });
    if (auto* is = d.getProperty ("items", {}).getArray())
        for (auto& i : *is)
            L.items.push_back ({ str (i.getProperty ("id", {})), str (i.getProperty ("sid", {})), str (i.getProperty ("name", "Sample")), str (i.getProperty ("folder", {})),
                                 static_cast<double> (i.getProperty ("dur", 0)), static_cast<int> (i.getProperty ("chs", 1)),
                                 static_cast<juce::int64> (i.getProperty ("at", 0)), static_cast<int> (i.getProperty ("root", -1)) });
    repair();
}

void SoundLibrary::save() const
{
    if (file == juce::File())
        return;
    auto v = toVar();
    juce::Array<juce::var> o;
    for (auto& s : open)
        o.add (s);
    v.getDynamicObject()->setProperty ("open", o);
    file.getParentDirectory().createDirectory();
    platform::saveLater (file, juce::JSON::toString (v, true));
}

void SoundLibrary::changed()
{
    save();
    if (onChange)
        onChange();
}

void SoundLibrary::repair()
{
    std::set<juce::String> ids;
    for (auto& f : L.folders)
        ids.insert (f.id);
    for (auto& f : L.folders)
        if (f.parent.isNotEmpty() && ids.count (f.parent) == 0)
            f.parent = {};
    // a folder inside itself (from a bad edit) comes back to the top
    for (auto& f : L.folders)
    {
        std::set<juce::String> seen { f.id };
        auto p = f.parent;
        while (p.isNotEmpty())
        {
            if (seen.count (p) != 0)
            {
                f.parent = {};
                break;
            }
            seen.insert (p);
            const auto* pf = folder (p);
            p = pf != nullptr ? pf->parent : juce::String();
        }
    }
    L.items.erase (std::remove_if (L.items.begin(), L.items.end(), [] (const Item& i) { return i.id.isEmpty() || i.sid.isEmpty(); }), L.items.end());
    for (auto& i : L.items)
        if (i.folder.isNotEmpty() && ids.count (i.folder) == 0)
            i.folder = {};
}

const SoundLibrary::Folder* SoundLibrary::folder (const juce::String& id) const
{
    for (auto& f : L.folders)
        if (f.id == id)
            return &f;
    return nullptr;
}

const SoundLibrary::Item* SoundLibrary::item (const juce::String& id) const
{
    for (auto& i : L.items)
        if (i.id == id)
            return &i;
    return nullptr;
}

const SoundLibrary::Item* SoundLibrary::bySid (const juce::String& sid) const
{
    for (auto& i : L.items)
        if (i.sid == sid)
            return &i;
    return nullptr;
}

std::vector<const SoundLibrary::Folder*> SoundLibrary::folders (const juce::String& parent) const
{
    std::vector<const Folder*> out;
    for (auto& f : L.folders)
        if (f.parent == parent)
            out.push_back (&f);
    std::stable_sort (out.begin(), out.end(), [] (auto* a, auto* b) { return natLess (a->name, b->name); });
    return out;
}

std::vector<const SoundLibrary::Item*> SoundLibrary::items (const juce::String& f) const
{
    std::vector<const Item*> out;
    for (auto& i : L.items)
        if (i.folder == f)
            out.push_back (&i);
    std::stable_sort (out.begin(), out.end(), [] (auto* a, auto* b) { return natLess (a->name, b->name); });
    return out;
}

int SoundLibrary::count (const juce::String& f) const
{
    if (f.isEmpty())
        return static_cast<int> (L.items.size());
    int n = static_cast<int> (items (f).size());
    for (auto* sub : folders (f))
        n += count (sub->id);
    return n;
}

juce::String SoundLibrary::path (const juce::String& id) const
{
    juce::StringArray n;
    for (auto* f = folder (id); f != nullptr; f = folder (f->parent))
        n.insert (0, f->name);
    return n.isEmpty() ? juce::String ("My sounds") : n.joinIntoString (" / ");
}

bool SoundLibrary::within (const juce::String& id, const juce::String& anc) const
{
    for (auto* f = folder (id); f != nullptr; f = folder (f->parent))
        if (f->id == anc)
            return true;
    return false;
}

std::vector<const SoundLibrary::Item*> SoundLibrary::search (const juce::String& q, int limit) const
{
    juce::StringArray words;
    words.addTokens (q.toLowerCase(), " \t-_.,/", "");
    words.removeEmptyStrings();
    if (words.isEmpty())
        return {};
    std::vector<std::pair<int, const Item*>> hits;
    for (auto& it : L.items)
    {
        const auto name = it.name.toLowerCase(), p = it.folder.isNotEmpty() ? path (it.folder).toLowerCase() : juce::String();
        juce::StringArray tokens;
        tokens.addTokens (name, " \t-_.,/()", "");
        int sc = 0;
        for (auto& w : words)
        {
            bool starts = false;
            for (auto& t : tokens)
                starts = starts || t.startsWith (w);
            if (starts)
                sc += 3;
            else if (name.contains (w))
                sc += 2;
            else if (p.contains (w))
                sc += 1;
            else
            {
                sc = 0;
                break;
            }
        }
        if (sc > 0)
            hits.emplace_back (sc, &it);
    }
    std::stable_sort (hits.begin(), hits.end(), [] (auto& a, auto& b) { return a.first != b.first ? a.first > b.first : natLess (a.second->name, b.second->name); });
    std::vector<const Item*> out;
    for (auto& h : hits)
        if (static_cast<int> (out.size()) < limit)
            out.push_back (h.second);
    return out;
}

juce::String SoundLibrary::uniq (const juce::String& name, const juce::String& parent, const juce::String& skip) const
{
    auto base = name.trim().substring (0, 40);
    if (base.isEmpty())
        base = "New folder";
    const auto has = [&] (const juce::String& n)
    {
        for (auto& f : L.folders)
            if (f.id != skip && f.parent == parent && f.name.equalsIgnoreCase (n))
                return true;
        return false;
    };
    auto n = base;
    for (int k = 2; has (n); ++k)
        n = base + " " + juce::String (k);
    return n;
}

void SoundLibrary::setOpen (const juce::String& id, bool on)
{
    if (on)
    {
        open.addIfNotAlreadyThere (id);
        for (auto* f = folder (id); f != nullptr; f = folder (f->parent))
            open.addIfNotAlreadyThere (f->parent);
    }
    else
        open.removeString (id);
    save();
}

juce::String SoundLibrary::newFolder (const juce::String& parent, const juce::String& name)
{
    const Folder f { newId ("f"), uniq (name, parent, {}), parent };
    L.folders.push_back (f);
    open.addIfNotAlreadyThere (parent);
    changed();
    return f.id;
}

bool SoundLibrary::renameFolder (const juce::String& id, const juce::String& name)
{
    for (auto& f : L.folders)
        if (f.id == id)
        {
            const auto n = name.trim().substring (0, 40);
            if (n.isEmpty() || n == f.name)
                return false;
            f.name = uniq (n, f.parent, f.id);
            changed();
            return true;
        }
    return false;
}

bool SoundLibrary::moveFolder (const juce::String& id, const juce::String& parent)
{
    for (auto& f : L.folders)
        if (f.id == id)
        {
            if (f.id == parent || (parent.isNotEmpty() && within (parent, id)) || f.parent == parent)
                return false;
            f.parent = parent;
            f.name = uniq (f.name, parent, f.id);
            setOpen (parent, true);
            changed();
            return true;
        }
    return false;
}

std::vector<juce::String> SoundLibrary::deleteFolder (const juce::String& id)
{
    if (folder (id) == nullptr)
        return {};
    undoSnap = L;
    canUndo = true;
    std::set<juce::String> gone { id };
    for (auto& f : L.folders)
        if (within (f.id, id))
            gone.insert (f.id);
    std::vector<juce::String> sids;
    for (auto& i : L.items)
        if (gone.count (i.folder) != 0)
            sids.push_back (i.sid);
    L.folders.erase (std::remove_if (L.folders.begin(), L.folders.end(), [&] (const Folder& f) { return gone.count (f.id) != 0; }), L.folders.end());
    L.items.erase (std::remove_if (L.items.begin(), L.items.end(), [&] (const Item& i) { return gone.count (i.folder) != 0; }), L.items.end());
    changed();
    return sids;
}

juce::String SoundLibrary::addItem (const juce::String& sid, const juce::String& name, const juce::String& f, double dur, int chs)
{
    for (auto& i : L.items)
        if (i.sid == sid && i.folder == f)
            return i.id;
    Item it { newId ("i"), sid, (name.isEmpty() ? juce::String ("Sample") : name).substring (0, 60), f, dur, chs, juce::Time::currentTimeMillis() };
    L.items.push_back (it);
    open.addIfNotAlreadyThere (f);
    changed();
    return it.id;
}

void SoundLibrary::setRoot (const juce::String& sid, int note)
{
    bool any = false;
    for (auto& i : L.items)
        if (i.sid == sid && i.root != note)
        {
            i.root = note;
            any = true;
        }
    if (any)
        changed();
}

bool SoundLibrary::renameItem (const juce::String& id, const juce::String& name)
{
    for (auto& i : L.items)
        if (i.id == id)
        {
            const auto n = name.trim().substring (0, 60);
            if (n.isEmpty() || n == i.name)
                return false;
            i.name = n;
            changed();
            return true;
        }
    return false;
}

int SoundLibrary::moveItems (const juce::StringArray& ids, const juce::String& f)
{
    int n = 0;
    for (auto& i : L.items)
        if (ids.contains (i.id) && i.folder != f)
        {
            i.folder = f;
            ++n;
        }
    if (n > 0)
    {
        open.addIfNotAlreadyThere (f);
        changed();
    }
    return n;
}

std::vector<juce::String> SoundLibrary::deleteItems (const juce::StringArray& ids)
{
    std::vector<juce::String> sids;
    for (auto& i : L.items)
        if (ids.contains (i.id))
            sids.push_back (i.sid);
    if (sids.empty())
        return {};
    undoSnap = L;
    canUndo = true;
    L.items.erase (std::remove_if (L.items.begin(), L.items.end(), [&] (const Item& i) { return ids.contains (i.id); }), L.items.end());
    changed();
    return sids;
}

bool SoundLibrary::undo()
{
    if (! canUndo)
        return false;
    L = undoSnap;
    canUndo = false;
    repair();
    changed();
    return true;
}

int SoundLibrary::merge (const juce::var& d)
{
    const auto* items = d.getProperty ("items", {}).getArray();
    if (items == nullptr)
        return 0;
    std::map<juce::String, juce::var> byId;
    if (auto* fs = d.getProperty ("folders", {}).getArray())
        for (auto& f : *fs)
            byId[f.getProperty ("id", {}).toString()] = f;
    std::map<juce::String, juce::String> fmap;
    std::function<juce::String (const juce::String&)> map = [&] (const juce::String& id) -> juce::String
    {
        if (id.isEmpty() || byId.count (id) == 0)
            return {};
        if (auto it = fmap.find (id); it != fmap.end())
            return it->second;
        const auto& f = byId[id];
        const auto parent = map (f.getProperty ("parent", {}).toString());
        const auto name = f.getProperty ("name", "Folder").toString();
        for (auto& x : L.folders)
            if (x.parent == parent && x.name.equalsIgnoreCase (name))
                return fmap[id] = x.id;
        const Folder nf { newId ("f"), name.substring (0, 40), parent };
        L.folders.push_back (nf);
        return fmap[id] = nf.id;
    };
    int n = 0;
    for (auto& it : *items)
    {
        const auto sid = it.getProperty ("sid", {}).toString();
        if (sid.isEmpty())
            continue;
        const auto f = map (it.getProperty ("folder", {}).toString());
        bool dup = false;
        for (auto& i : L.items)
            dup = dup || (i.sid == sid && i.folder == f);
        if (dup)
            continue;
        L.items.push_back ({ newId ("i"), sid, it.getProperty ("name", "Sample").toString().substring (0, 60), f, static_cast<double> (it.getProperty ("dur", 0)),
                             static_cast<int> (it.getProperty ("chs", 1)), juce::Time::currentTimeMillis(), static_cast<int> (it.getProperty ("root", -1)) });
        ++n;
    }
    repair();
    changed();
    return n;
}
} // namespace bb::model
