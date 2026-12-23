#include "ui/AboutWindows.h"

#include "ui/Theme.h"

#include <NoticesData.h>

namespace bb::ui
{
namespace
{
struct Section
{
    juce::String title, licence, text;
};

std::vector<Section> sections()
{
    // THIRD_PARTY_NOTICES.txt: a header, then one block per component starting with a line of '=' and "== Name"
    const auto all = juce::String::fromUTF8 (NoticesData::THIRD_PARTY_NOTICES_txt, NoticesData::THIRD_PARTY_NOTICES_txtSize).replace ("\r\n", "\n");
    std::vector<Section> out;
    const juce::String bar ("================================================================================\n");
    int at = all.indexOf (bar);
    while (at >= 0)
    {
        const int next = all.indexOf (at + bar.length(), bar);
        const auto block = all.substring (at + bar.length(), next < 0 ? all.length() : next);
        Section s;
        s.title = block.upToFirstOccurrenceOf ("\n", false, false).fromFirstOccurrenceOf ("== ", false, false);
        s.licence = block.fromFirstOccurrenceOf ("Licence: ", false, false).upToFirstOccurrenceOf ("\n", false, false);
        s.text = block.trimEnd();
        out.push_back (s);
        at = next;
    }
    return out;
}

class Licences final : public juce::Component, private juce::ListBoxModel
{
public:
    Licences() : all (sections())
    {
        search.setTextToShowWhenEmpty ("Search", colours::dim);
        search.onTextChange = [this] { filter(); };
        list.setModel (this);
        list.setRowHeight (40);
        list.setColour (juce::ListBox::backgroundColourId, colours::bg0);
        text.setMultiLine (true);
        text.setReadOnly (true);
        text.setScrollbarsShown (true);
        text.setFont (juce::FontOptions ("Consolas", 13.0f, juce::Font::plain));
        copy.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (allText()); };
        save.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Save the licences", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Beatbench licences.txt"),
                                                           "*.txt");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
            {
                if (fc.getResult() != juce::File())
                    fc.getResult().replaceWithText (allText());
            });
        };
        for (auto* c : std::initializer_list<juce::Component*> { &search, &list, &text, &copy, &save })
            addAndMakeVisible (c);
        filter();
        setSize (860, 600);
    }

private:
    int getNumRows() override { return static_cast<int> (shown.size()); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= getNumRows())
            return;
        const auto& s = all[static_cast<size_t> (shown[static_cast<size_t> (row)])];
        g.fillAll (selected ? juce::Colour (0xff5fd6bd).withAlpha (.25f) : colours::bg0);
        g.setColour (colours::ink);
        g.setFont (font (Face::interSemiBold, 13));
        g.drawText (s.title, 10, 3, w - 14, 18, juce::Justification::centredLeft, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 12));
        g.drawText (s.licence, 10, 21, w - 14, 16, juce::Justification::centredLeft, true);
        juce::ignoreUnused (h);
    }
    void selectedRowsChanged (int row) override
    {
        if (row >= 0 && row < getNumRows())
            text.setText (all[static_cast<size_t> (shown[static_cast<size_t> (row)])].text, false);
    }
    void filter()
    {
        shown.clear();
        const auto q = search.getText().trim();
        for (size_t i = 0; i < all.size(); ++i)
            if (q.isEmpty() || all[i].title.containsIgnoreCase (q) || all[i].licence.containsIgnoreCase (q) || all[i].text.containsIgnoreCase (q))
                shown.push_back (static_cast<int> (i));
        list.updateContent();
        list.selectRow (0);
        if (shown.empty())
            text.clear();
    }
    juce::String allText() const { return juce::String::fromUTF8 (NoticesData::THIRD_PARTY_NOTICES_txt, NoticesData::THIRD_PARTY_NOTICES_txtSize); }
    void paint (juce::Graphics& g) override { g.fillAll (colours::bg1); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto bottom = r.removeFromBottom (32);
        save.setBounds (bottom.removeFromRight (130));
        bottom.removeFromRight (8);
        copy.setBounds (bottom.removeFromRight (100));
        r.removeFromBottom (8);
        auto left = r.removeFromLeft (290);
        search.setBounds (left.removeFromTop (30));
        left.removeFromTop (6);
        list.setBounds (left);
        r.removeFromLeft (10);
        text.setBounds (r);
    }

    std::vector<Section> all;
    std::vector<int> shown;
    juce::TextEditor search, text;
    juce::ListBox list;
    juce::TextButton copy { "Copy" }, save { "Save as text..." };
    std::unique_ptr<juce::FileChooser> chooser;
};

class About final : public juce::Component
{
public:
    About()
    {
        licences.onClick = [this] { showLicences (getTopLevelComponent()); };
        terms.onClick = [this]
        {
            juce::PopupMenu m;
            m.addItem ("Gemini API terms", [] { juce::URL ("https://ai.google.dev/gemini-api/terms").launchInDefaultBrowser(); });
            m.addItem ("Google privacy policy", [] { juce::URL ("https://policies.google.com/privacy").launchInDefaultBrowser(); });
            m.addSeparator();
            m.addItem ("Anthropic terms", [] { juce::URL ("https://www.anthropic.com/legal/commercial-terms").launchInDefaultBrowser(); });
            m.addItem ("Anthropic privacy policy", [] { juce::URL ("https://www.anthropic.com/legal/privacy").launchInDefaultBrowser(); });
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&terms));
        };
        for (auto* c : { &licences, &terms })
            addAndMakeVisible (c);
        setSize (520, 366);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::bg1);
        g.setColour (colours::ink);
        g.setFont (font (Face::groteskBold, 26));
        g.drawText ("Beatbench", 24, 20, 300, 34, juce::Justification::centredLeft, false);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 13));
        juce::StringArray lines {
            "Native " BB_VERSION_STRING " for Windows",
            juce::String (juce::CharPointer_UTF8 ("\xc2\xa9 ")) + juce::String (juce::Time::getCurrentTime().getYear()) + " the Beatbench authors. Free and open source (AGPL-3.0): github.com/MacszB/Beatbench",
            "Made with JUCE.",
            "ASIO is a trademark and software of Steinberg Media Technologies GmbH.",
            "MP3 encoding by LAME, LGPL licensed (lame.sourceforge.io).",
            "Fonts: Inter and Space Grotesk, SIL Open Font License.",
            "Recorded instruments by Versilian Studios, FreePats, Karoryfer Lecolds, Jeff Learman and others (see the licences).",
            "The assistant sends your messages and a summary of the project only to the provider you choose in Settings > Assistant."
        };
        int y = 66;
        for (auto& l : lines)
        {
            g.drawFittedText (l, 24, y, getWidth() - 48, 34, juce::Justification::topLeft, 2, 1.0f);
            y += l.length() > 70 ? 36 : 22;
        }
    }
    void resized() override
    {
        licences.setBounds (24, getHeight() - 52, 180, 30);
        terms.setBounds (214, getHeight() - 52, 160, 30);
    }

private:
    juce::TextButton licences { "Open-source licences" }, terms { "AI provider terms" };
};

class Report final : public juce::Component
{
public:
    Report (const juce::String& form, std::function<void()> copied) : onCopied (std::move (copied))
    {
        text.setMultiLine (true, true);
        text.setReturnKeyStartsNewLine (true);
        text.setFont (font (Face::interRegular, 14));
        text.setIndents (10, 8);
        text.setText (form, false);
        send.onClick = [this]
        {
            copyIt();
            juce::URL (discordInvite).launchInDefaultBrowser();
        };
        copy.onClick = [this] { copyIt(); };
        for (auto* c : std::initializer_list<juce::Component*> { &text, &send, &copy })
            addAndMakeVisible (c);
        setSize (560, 440);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::bg1);
        g.setColour (colours::ink);
        g.setFont (font (Face::interRegular, 14));
        g.drawFittedText ("Fill in the first three lines. Nothing is sent by itself: the button copies the text and opens the Beatbench Discord, where you paste it in a bug report.",
                          getLocalBounds().reduced (16, 12).removeFromTop (42), juce::Justification::topLeft, 2, 1.0f);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 12);
        r.removeFromTop (48);
        auto b = r.removeFromBottom (32);
        r.removeFromBottom (12);
        send.setBounds (b.removeFromRight (190));
        b.removeFromRight (8);
        copy.setBounds (b.removeFromRight (100));
        text.setBounds (r);
    }

private:
    void copyIt()
    {
        juce::SystemClipboard::copyTextToClipboard (text.getText());
        if (onCopied)
            onCopied();
    }
    juce::TextEditor text;
    juce::TextButton send { "Copy and open Discord" }, copy { "Copy" };
    std::function<void()> onCopied;
};

void launch (juce::Component* parent, std::unique_ptr<juce::Component> content, const juce::String& title)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (content.release());
    o.dialogTitle = title;
    o.dialogBackgroundColour = colours::bg1;
    o.componentToCentreAround = parent;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}
} // namespace

void showAbout (juce::Component* parent) { launch (parent, std::make_unique<About>(), "About Beatbench"); }
void showReport (juce::Component* parent, const juce::String& form, std::function<void()> onCopied) { launch (parent, std::make_unique<Report> (form, std::move (onCopied)), "Report a problem"); }
void showLicences (juce::Component* parent) { launch (parent, std::make_unique<Licences>(), "Open-source licences"); }
} // namespace bb::ui
