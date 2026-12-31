#pragma once

#include "model/Battle.h"
#include "model/SoundLibrary.h"

#include "model/SoundCatalog.h"
#include "ui/Guide.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <functional>
#include <set>

// The browser on the left (index.html <aside id="browser">, shell.js B.browser, picker.js
// B.soundTree): a search box, then Sounds (20 categories that open and close; a search lists the
// matching sounds instead), Patterns of the current project and the built-in Grooves. Clicking a
// sound previews it. 224 px wide (plan "Native UI > Layout").
namespace bb::ui
{
class Browser final : public juce::Component, public SpotSource, private juce::ScrollBar::Listener, private juce::Timer
{
public:
    static constexpr int width = 224;

    Browser();
    std::function<void (const juce::String& soundId)> onPreview;
    std::function<bool()> isPreviewing;   // the sound clicked last is still playing
    std::function<void()> onStopPreview;
    std::function<void (const juce::String& hint)> onHint;
    void setProject (const juce::var& project); // its patterns are listed
    void setLibrary (model::SoundLibrary* library) { lib = library; rebuild(); }
    void refresh() { rebuild(); }
    // My sounds
    std::function<void (const juce::String& sid)> onLibPreview;
    std::function<void (const juce::String& sid, const juce::String& name)> onAddSampler;
    std::function<void (const juce::String& folder)> onLibImport;
    std::function<void()> onLibBackup, onLibRestore;
    std::function<void()> onAiVocal; // typed words, said or sung (ui/AiVocalWindow)
    std::function<void (const juce::String& message, std::function<void()> undo)> onToast;
    // Beatbattles: a battle's sounds, listed under My sounds until it is finished
    void setBattle (model::Battle* b) { battle = b; rebuild(); }
    std::function<void()> onBattleStart, onBattleImport, onBattleFinish;
    std::function<void (const juce::StringArray& ids)> onBattleAdd, onBattleKeep; // to the rack; into My sounds
    bool isOnBattle (juce::Point<int> p) const; // for files dropped here
    // patterns and grooves
    std::function<void (const juce::String& patternId)> onSelectPattern, onRenamePattern;
    std::function<void (const juce::String& patternId)> onPatternMenu; // right-click a pattern (shell.js B.patMenu)
    std::function<void (int grooveIndex)> onGroove;
    // the My sounds folder at a point (for files dropped on the browser): "" for the top
    juce::String libFolderAt (juce::Point<int> p) const;
    juce::StringArray openCategories() const;
    void setOpenCategories (const juce::StringArray& names);
    std::function<void()> onOpenCategoriesChanged;
    // which built-in sounds are listed: all, the synthetic ones or the organic (recorded) ones
    model::SoundNature soundNature() const { return static_cast<model::SoundNature> (nature.getChosen()); }
    void setSoundNature (model::SoundNature n);
    std::function<void()> onSoundNatureChanged;
    juce::Rectangle<int> stopBar() const; // while a longer sound plays: its name and Stop, over the list's end
    bool showsStop() const { return playingShown; }
    juce::Rectangle<int> rowForTest (const juce::String& id) const;
    juce::StringArray soundsForTest() const; // the ids of the sounds listed now
    void searchForTest (const juce::String& q) { search.setText (q, false); rebuild(); }

    std::vector<juce::Rectangle<int>> spotsFor (const juce::String& id, bool reveal) override; // "browser-cat:Kicks": it and its sounds
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    enum class Kind { header, category, sound, pattern, groove, note, libRoot, libActions, libFolder, libItem, battleRoot, battleActions, sub };
    struct Row
    {
        Kind kind;
        juce::String id, text, small;
        juce::Colour colour;
        bool open = false;
        int depth = 0;
        bool battle = false; // a folder or sound of the battle, not of My sounds
    };
    void libRows (model::SoundLibrary& from, const juce::String& parent, int depth, bool ofBattle);
    void battleRows();
    void battleMenu (const juce::String& folder);
    std::vector<std::pair<const char*, int>> battleButtons() const; // the row of buttons: their words and widths
    juce::StringArray battleIds (const juce::String& folder) const; // the sounds in it and the folders inside
    model::SoundLibrary* libOf (const Row& r) const { return r.battle ? (battle != nullptr ? &battle->sounds() : nullptr) : lib; }
    model::Battle* battle = nullptr;
    void itemMenu (const juce::String& id);
    void folderMenu (const juce::String& id);
    void rename (bool folder, const juce::String& id);
    model::SoundLibrary* lib = nullptr;
    juce::StringArray libSel;
    void rebuild();
    void scrollBarMoved (juce::ScrollBar*, double) override { repaint(); }
    int rowHeight (const Row& r) const;
    int rowAt (int y) const;
    int topOf (int row) const; // on the screen
    juce::String hintFor (const Row& r) const;

    juce::TextEditor search;
    ChoiceSwitch nature { { "All", "Synthetic", "Organic" } }; // (in SoundNature's order)
    juce::ScrollBar scroll { true };
    int panFromY = -1;      // a middle-drag moving the list (B.pan)
    double panStart = 0;
    std::vector<Row> rows;
    std::set<juce::String> open;
    juce::var project;
    int hover = -1, selectedSound = -1;
    // the sound clicked last, while it plays: its row's dot is a stop square, and a bar at the bottom says so
    void startedPreview (const Row& r);
    void timerCallback() override;
    juce::String playingId, playingName;
    juce::uint32 playingSince = 0;
    bool playingShown = false;
    juce::Rectangle<int> listArea;
};
} // namespace bb::ui
