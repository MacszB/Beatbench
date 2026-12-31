#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <vector>

// My sounds (samples.js B.lib): your own samples, in folders. Kept as JSON in the app's data folder
// (library\index.json); the audio itself is in the SampleStore, named by each item's sid. The same
// shape as the web app's, so a My sounds backup moves between the two.
namespace bb::model
{
class SoundLibrary
{
public:
    struct Folder
    {
        juce::String id, name, parent; // parent empty: at the top
    };
    struct Item
    {
        juce::String id, sid, name, folder; // folder empty: at the top
        double dur = 0;
        int chs = 1;
        juce::int64 at = 0;
        int root = -1; // the note it is on, when that is known for sure (an AI vocal's); -1: it is listened for
    };

    SoundLibrary() = default;
    explicit SoundLibrary (juce::File file);
    void load (juce::File file);
    void save() const;
    std::function<void()> onChange; // after every change (it is saved first)

    const std::vector<Folder>& allFolders() const noexcept { return L.folders; }
    const std::vector<Item>& allItems() const noexcept { return L.items; }
    const Folder* folder (const juce::String& id) const;
    const Item* item (const juce::String& id) const;
    const Item* bySid (const juce::String& sid) const;
    std::vector<const Folder*> folders (const juce::String& parent) const; // sorted by name, numbers in order
    std::vector<const Item*> items (const juce::String& folder) const;
    int count (const juce::String& folder) const; // sounds in it and the folders inside it
    juce::String path (const juce::String& folder) const;
    bool within (const juce::String& id, const juce::String& ancestor) const;
    std::vector<const Item*> search (const juce::String& query, int limit = 100) const;

    juce::String newFolder (const juce::String& parent, const juce::String& name = "New folder");
    bool renameFolder (const juce::String& id, const juce::String& name);
    bool moveFolder (const juce::String& id, const juce::String& parent);
    std::vector<juce::String> deleteFolder (const juce::String& id); // the sids of the sounds that went
    juce::String addItem (const juce::String& sid, const juce::String& name, const juce::String& folder, double dur, int chs);
    void setRoot (const juce::String& sid, int note);
    bool renameItem (const juce::String& id, const juce::String& name);
    int moveItems (const juce::StringArray& ids, const juce::String& folder);
    std::vector<juce::String> deleteItems (const juce::StringArray& ids); // the sids of the sounds that went
    bool undo(); // brings back what the last delete took

    // which folders are open in the browser ("" is My sounds itself)
    bool isOpen (const juce::String& id) const { return open.contains (id); }
    void setOpen (const juce::String& id, bool on);

    // the web app's shape: {folders: [{id, name, parent}], items: [{id, sid, name, folder, dur, chs, at}]}
    juce::var toVar() const;
    void fromVar (const juce::var& d);
    // a My sounds backup (or the web app's) joins what is here: folders by name, sounds not already in them
    int merge (const juce::var& backup);

private:
    struct Data
    {
        std::vector<Folder> folders;
        std::vector<Item> items;
    };
    void repair();
    void changed();
    juce::String uniq (const juce::String& name, const juce::String& parent, const juce::String& skip) const;
    static juce::String newId (const char* prefix);

    juce::File file;
    Data L, undoSnap;
    bool canUndo = false;
    juce::StringArray open;
};
} // namespace bb::model
