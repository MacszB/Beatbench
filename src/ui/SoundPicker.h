#pragma once

#include "model/SoundCatalog.h"
#include "model/SoundLibrary.h"
#include "ui/Widgets.h"

#include <functional>
#include <optional>

// Choosing a channel's sound: every built-in sound by category (and My sounds), a search, and each one heard with a click or
// the arrow keys, on its own or in the beat as it plays. Enter, a double-click or "Use this sound" takes it; Escape leaves
// everything as it was.
namespace bb::ui
{
class SoundPicker final : public juce::Component, private juce::KeyListener, private juce::Timer
{
public:
    struct Request
    {
        juce::String title;   // "Sound for Kick"
        juce::String current; // the sound it has now (ticked; its category is open)
        std::function<void (const juce::String& soundId)> pick;
        std::function<void (const juce::String& libItemId)> pickMine; // empty: My sounds aren't offered
        std::function<void (const juce::String& soundId)> tryOut;     // the channel plays it for now; empty id: back to its own. Empty: no "Try it in the beat"
    };
    struct Host
    {
        std::function<void (const juce::String& soundId)> preview;
        std::function<void (const juce::String& sid)> previewMine;
        std::function<bool()> isPreviewing, isPlaying;
        std::function<void()> stopPreview, togglePlay, onClosed;
        model::SoundLibrary* library = nullptr;
    } host;

    SoundPicker();
    ~SoundPicker() override;
    void open (Request r);
    void close(); // without choosing
    bool isOpen() const { return isVisible(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

    // for the self-test
    int count() const { return static_cast<int> (rows.size()); }
    void searchForTest (const juce::String& q) { search.setText (q, false); if (q.isNotEmpty()) catList.selectRow (0); fill(); }
    void selectForTest (int row) { list.selectRow (row); }
    bool chooseForTest (const juce::String& id);
    void beatForTest (bool on) { beat.setToggleState (on, juce::sendNotificationSync); }
    juce::String selectedId() const;

private:
    struct Row
    {
        const model::SoundInfo* sound = nullptr;
        const model::SoundLibrary::Item* mine = nullptr;
        juce::String id() const { return sound != nullptr ? sound->id : mine != nullptr ? mine->id : juce::String(); }
        juce::String name() const { return sound != nullptr ? sound->name : mine != nullptr ? mine->name : juce::String(); }
    };
    struct Cats final : juce::ListBoxModel
    {
        explicit Cats (SoundPicker& o) : owner (o) {}
        int getNumRows() override { return static_cast<int> (owner.cats.size()); }
        void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool on) override;
        void selectedRowsChanged (int row) override;
        juce::String getNameForRow (int row) override;
        SoundPicker& owner;
    };
    struct Sounds final : juce::ListBoxModel
    {
        explicit Sounds (SoundPicker& o) : owner (o) {}
        int getNumRows() override { return owner.count(); }
        void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool on) override;
        void listBoxItemClicked (int row, const juce::MouseEvent&) override;
        void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { owner.choose(); }
        void selectedRowsChanged (int row) override;
        juce::String getNameForRow (int row) override;
        SoundPicker& owner;
    };
    struct Cat
    {
        juce::String name; // empty: all sounds
        juce::Colour colour;
        int sounds = 0;
        bool mine = false;
    };
    void timerCallback() override;
    bool keyPressed (const juce::KeyPress&, juce::Component*) override; // the search box's
    bool handleKey (const juce::KeyPress&, bool typing);
    juce::Rectangle<int> panel() const;
    void fillCats();
    void fill();
    void hear (int row);
    void stopTrying();
    void choose();
    void finish();
    void refreshButtons();

    Request req;
    Cats catModel { *this };
    Sounds soundModel { *this };
    std::vector<Cat> cats;
    std::vector<Row> rows;
    juce::TextEditor search;
    ChoiceSwitch nature { { "All", "Synthetic", "Organic" } }; // (in SoundNature's order)
    juce::ListBox catList, list;
    juce::ToggleButton beat { "Try it in the beat" };
    juce::TextButton play, cancel { "Cancel" }, use { "Use this sound" }, closeBtn { juce::CharPointer_UTF8 ("\xc3\x97") };
    juce::String heard; // the row heard last (its button shows Stop while it sounds)
    juce::uint32 heardAt = 0;
    bool trying = false, sounding = false, quiet = false;
};
} // namespace bb::ui
