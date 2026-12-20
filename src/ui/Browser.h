#pragma once

#include "model/SoundCatalog.h"
#include "ui/Theme.h"

#include <functional>
#include <set>

// The browser on the left (index.html <aside id="browser">, shell.js B.browser, picker.js
// B.soundTree): a search box, then Sounds (20 categories that open and close; a search lists the
// matching sounds instead), Patterns of the current project and the built-in Grooves. Clicking a
// sound previews it. 224 px wide (plan "Native UI > Layout").
namespace bb::ui
{
class Browser final : public juce::Component, private juce::ScrollBar::Listener
{
public:
    static constexpr int width = 224;

    Browser();
    std::function<void (const juce::String& soundId)> onPreview;
    std::function<void (const juce::String& hint)> onHint;
    void setProject (const juce::var& project); // its patterns are listed
    juce::StringArray openCategories() const;
    void setOpenCategories (const juce::StringArray& names);
    std::function<void()> onOpenCategoriesChanged;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    enum class Kind { header, category, sound, pattern, groove, note };
    struct Row
    {
        Kind kind;
        juce::String id, text, small;
        juce::Colour colour;
        bool open = false;
    };
    void rebuild();
    void scrollBarMoved (juce::ScrollBar*, double) override { repaint(); }
    int rowHeight (const Row& r) const;
    int rowAt (int y) const;
    juce::String hintFor (const Row& r) const;

    juce::TextEditor search;
    juce::ScrollBar scroll { true };
    std::vector<Row> rows;
    std::set<juce::String> open;
    juce::var project;
    int hover = -1, selectedSound = -1;
    juce::Rectangle<int> listArea;
};
} // namespace bb::ui
