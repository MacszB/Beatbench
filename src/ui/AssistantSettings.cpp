#include "ui/AssistantSettings.h"

#include "platform/KeyStore.h"

namespace bb::ui
{
namespace
{
const juce::Colour mint (0xff5fd6bd);
const juce::StringArray kinds { "builtin", "offline", "gemini", "claude", "local" };
const juce::StringArray kindNames { "Built-in helper (no account)", "Offline AI (free, on this PC)", "Gemini (Google)", "Claude (Anthropic)", "Local model (Ollama, LM Studio...)" };
juce::String modelKey (const juce::String& k) { return "aiModel_" + k; }
} // namespace

juce::String keyName (const juce::String& kind) { return "assistant/" + kind; }

std::unique_ptr<assistant::Provider> providerFromSettings (const model::Settings& s)
{
    const auto k = s.get ("aiProvider").toString();
    if (k != "gemini" && k != "claude" && k != "local")
        return nullptr;
    assistant::ProviderConfig c;
    c.kind = k;
    c.key = platform::KeyStore::system().read (keyName (k));
    c.model = s.get (modelKey (k)).toString().trim();
    if (k == "local")
        c.baseUrl = s.get ("aiLocalUrl").toString().trim();
    if (k != "local" && c.key.isEmpty())
        return nullptr; // no key yet: the built-in helper answers
    return assistant::makeProvider (c);
}

juce::String providerNameFromSettings (const model::Settings& s)
{
    const auto p = providerFromSettings (s);
    return p != nullptr ? p->name() : juce::String();
}

AssistantSettings::AssistantSettings (model::Settings& s) : settings (s)
{
    for (int i = 0; i < kinds.size(); ++i)
        providerBox.addItem (kindNames[i], i + 1);
    providerBox.setTooltip ("Who answers in the assistant. The built-in helper and the offline AI need no account, and nothing you write leaves this PC.");
    providerBox.onChange = [this]
    {
        settings.set ("aiProvider", kinds[std::max (0, providerBox.getSelectedId() - 1)]);
        status.clear();
        rebuild();
        if (onChange)
            onChange();
    };
    keyEdit.setPasswordCharacter (0x2022);
    keyEdit.setTextToShowWhenEmpty ("Paste the API key here", colours::dim);
    keyEdit.onReturnKey = [this] { saveKey(); };
    keyEdit.setTitle ("API key");
    modelEdit.setTooltip ("Leave empty for the default");
    modelEdit.onFocusLost = [this] { settings.set (modelKey (kind()), modelEdit.getText().trim()); if (onChange) onChange(); };
    modelEdit.onReturnKey = modelEdit.onFocusLost;
    urlEdit.setTextToShowWhenEmpty ("http://localhost:11434/v1", colours::dim);
    urlEdit.setTooltip ("The address of an OpenAI-compatible server on this computer or your network");
    urlEdit.onFocusLost = [this] { settings.set ("aiLocalUrl", urlEdit.getText().trim()); if (onChange) onChange(); };
    urlEdit.onReturnKey = urlEdit.onFocusLost;
    saveKeyButton.onClick = [this] { saveKey(); };
    removeButton.onClick = [this]
    {
        platform::KeyStore::system().remove (keyName (kind()));
        status = "Key removed from this computer.";
        statusColour = colours::dim;
        rebuild();
        if (onChange)
            onChange();
    };
    testButton.onClick = [this]
    {
        if (testing)
            return;
        if (! keyEdit.isEmpty())
            saveKey();
        auto p = providerFromSettings (settings);
        if (p == nullptr)
        {
            status = kind() == "builtin" ? juce::String ("The built-in helper needs no connection.") : juce::String ("Paste a key first.");
            statusColour = colours::dim;
            repaint();
            return;
        }
        status = "Testing...";
        statusColour = colours::dim;
        testing = true;
        testDone = false;
        repaint();
        if (tester.joinable())
            tester.join();
        tester = std::thread ([this, prov = std::shared_ptr<assistant::Provider> (std::move (p))]
        {
            const auto r = prov->test();
            const juce::ScopedLock sl (lock);
            testResult = r;
            testDone = true;
        });
        startTimerHz (10);
    };
    downloadButton.onClick = [this]
    {
        if (offline->downloading())
            offline->stopDownload();
        else
            offline->download();
        startTimerHz (10);
        rebuild();
    };
    forgetButton.setTooltip ("Frees its space on the disk. You can download it again later.");
    forgetButton.onClick = [this]
    {
        const auto r = offline->ai.remove();
        status = r.wasOk() ? juce::String ("Deleted. The built-in helper answers now.") : r.getErrorMessage();
        statusColour = r.wasOk() ? colours::dim : juce::Colour (0xffff8a8a);
        rebuild();
        if (onChange)
            onChange();
    };
    cardToggle.setTooltip ("Off: it uses only the processor. Turn it off if the offline AI doesn't start or games need the graphics card.");
    cardToggle.onClick = [this]
    {
        settings.set ("aiOfflineCard", cardToggle.getToggleState());
        offline->ai.stop();
    };
    getKeyButton.onClick = [] { juce::URL ("https://aistudio.google.com/app/apikey").launchInDefaultBrowser(); };
    consoleButton.onClick = [] { juce::URL ("https://platform.claude.com/").launchInDefaultBrowser(); };
    for (auto* h : { &terms, &privacy })
    {
        h->setFont (font (Face::interRegular, 13), false, juce::Justification::centredLeft);
        h->setColour (juce::HyperlinkButton::textColourId, mint);
    }
    for (auto* c : std::initializer_list<juce::Component*> { &providerBox, &keyEdit, &modelEdit, &urlEdit, &saveKeyButton, &testButton, &removeButton, &getKeyButton,
                                                             &consoleButton, &terms, &privacy, &downloadButton, &forgetButton, &cardToggle })
        addChildComponent (c);
    providerBox.setVisible (true);
    rebuild();
}

AssistantSettings::~AssistantSettings()
{
    *alive = false;
    stopTimer();
    if (tester.joinable())
        tester.join();
}

juce::String AssistantSettings::kind() const
{
    const auto k = settings.get ("aiProvider").toString();
    return kinds.contains (k) ? k : juce::String ("builtin");
}

void AssistantSettings::saveKey()
{
    const auto k = keyEdit.getText().trim();
    if (k.isEmpty() || kind() == "builtin")
        return;
    if (platform::KeyStore::system().write (keyName (kind()), k))
    {
        status = "Key saved in Windows Credential Manager.";
        statusColour = mint;
    }
    else
    {
        status = "The key couldn't be saved.";
        statusColour = juce::Colour (0xffff8a8a);
    }
    keyEdit.clear();
    rebuild();
    if (onChange)
        onChange();
}

juce::String AssistantSettings::offlineState() const
{
    const auto size = juce::String (static_cast<double> (assistant::OfflineAi::downloadBytes()) / 1e9, 1) + " GB";
    if (offline->downloading())
        return offline->doing() == "Checking" ? juce::String ("Checking that it arrived in one piece...")
                                              : "Downloading: " + juce::String (juce::roundToInt (offline->progress() * 100)) + "% of " + size + ". You can close this window and keep working.";
    if (offline->ai.installed())
        return "Downloaded and ready. It wakes up when you write to it, and sleeps after ten quiet minutes.";
    const auto wrong = offline->problem();
    return wrong.isNotEmpty() ? wrong : "Not downloaded yet: a one-time download of " + size + ". Until then the built-in helper answers.";
}

void AssistantSettings::timerCallback()
{
    if (const bool now = offline->downloading(); now || wasDownloading)
    {
        if (now != wasDownloading)
        {
            rebuild();
            if (! now && onChange)
                onChange();
        }
        wasDownloading = now;
        repaint();
        if (! testing)
        {
            if (! now)
                stopTimer();
            return;
        }
    }
    const juce::ScopedLock sl (lock);
    if (! testDone)
        return;
    stopTimer();
    testing = false;
    status = testResult.isEmpty() ? juce::String ("Connected. The assistant uses it now.") : testResult;
    statusColour = testResult.isEmpty() ? mint : juce::Colour (0xffff8a8a);
    repaint();
}

void AssistantSettings::rebuild()
{
    const auto k = kind();
    providerBox.setSelectedId (kinds.indexOf (k) + 1, juce::dontSendNotification);
    const bool away = k != "builtin" && k != "offline"; // a server answers
    if (k == "offline" && offline->downloading())
        startTimerHz (10);
    downloadButton.setVisible (k == "offline" && (offline->downloading() || ! offline->ai.installed()));
    downloadButton.setButtonText (offline->downloading() ? "Stop" : offline->problem().isNotEmpty() ? "Try again" : "Download");
    forgetButton.setVisible (k == "offline" && ! offline->downloading() && offline->ai.installed());
    cardToggle.setVisible (k == "offline");
    cardToggle.setToggleState (settings.get ("aiOfflineCard").isVoid() || static_cast<bool> (settings.get ("aiOfflineCard")), juce::dontSendNotification);
    const bool keyed = k == "gemini" || k == "claude";
    const bool hasKey = keyed && platform::KeyStore::system().read (keyName (k)).isNotEmpty();
    keyState = ! keyed ? juce::String() : hasKey ? juce::String ("A key is saved on this computer.") : juce::String ("No key yet.");
    keyEdit.setVisible (keyed);
    keyEdit.setTextToShowWhenEmpty (hasKey ? "Paste a new key to replace it" : "Paste the API key here", colours::dim);
    saveKeyButton.setVisible (keyed);
    removeButton.setVisible (hasKey);
    testButton.setVisible (away);
    modelEdit.setVisible (away);
    modelEdit.setText (settings.get (modelKey (k)).toString(), false);
    modelEdit.setTextToShowWhenEmpty (k == "claude" ? "claude-sonnet-5-5 (default)" : k == "gemini" ? "a current Flash model (default)" : "the server's first model (default)", colours::dim);
    urlEdit.setVisible (k == "local");
    urlEdit.setText (settings.get ("aiLocalUrl").toString(), false);
    getKeyButton.setVisible (k == "gemini");
    consoleButton.setVisible (k == "claude");
    terms.setVisible (keyed);
    privacy.setVisible (keyed);
    if (k == "gemini")
    {
        terms.setButtonText ("Gemini API terms");
        terms.setURL (juce::URL ("https://ai.google.dev/gemini-api/terms"));
        privacy.setButtonText ("Google privacy policy");
        privacy.setURL (juce::URL ("https://policies.google.com/privacy"));
    }
    else if (k == "claude")
    {
        terms.setButtonText ("Anthropic terms");
        terms.setURL (juce::URL ("https://www.anthropic.com/legal/commercial-terms"));
        privacy.setButtonText ("Anthropic privacy policy");
        privacy.setURL (juce::URL ("https://www.anthropic.com/legal/privacy"));
    }
    setSize (getWidth(), idealHeight());
    resized();
    repaint();
}

int AssistantSettings::idealHeight() const
{
    const auto k = kind();
    int h = 70; // provider
    if (k == "gemini")
        h += 120; // the three steps and the note
    if (k == "claude")
        h += 50;
    if (k == "gemini" || k == "claude")
        h += 90; // key row, state
    if (k == "local")
        h += 70;
    if (k == "offline")
        h += 250;
    else if (k != "builtin")
        h += 110; // model, test, status
    if (k == "gemini" || k == "claude")
        h += 70; // what is sent, terms
    return h;
}

void AssistantSettings::paint (juce::Graphics& g)
{
    const auto k = kind();
    const auto label = [&] (const juce::String& t, juce::Rectangle<int> r, bool strong = false)
    {
        g.setColour (strong ? colours::ink : colours::dim);
        g.setFont (font (strong ? Face::interSemiBold : Face::interRegular, strong ? 14.0f : 13.0f));
        g.drawFittedText (t, r, juce::Justification::topLeft, 4, 1.0f);
    };
    const int w = getWidth() - 24;
    label ("Provider", { 12, 6, 200, 20 }, true);
    label ("Who answers in the assistant", { 12, 26, 260, 18 });
    int y = 70;
    if (k == "gemini")
    {
        label ("Get a free Gemini key", { 12, y, w, 20 }, true);
        label ("1. Sign in to Google AI Studio with a Google account.\n2. Press Create API key.\n3. Paste the key here and press Save key.", { 12, y + 22, w - 210, 60 });
        label ("The free tier has request limits, and Google may use free-tier prompts to improve its products.", { 12, y + 84, w, 34 });
        y += 120;
    }
    if (k == "claude")
    {
        label ("Create an API key in the Claude Console (an Anthropic account, billed per use), then paste it here.", { 12, y, w - 210, 44 });
        y += 50;
    }
    if (k == "gemini" || k == "claude")
    {
        label ("API key", { 12, y, 200, 20 }, true);
        label (keyState + " It is kept in Windows Credential Manager, never in the settings or project files.", { 12, y + 56, w, 34 });
        y += 90;
    }
    if (k == "local")
    {
        label ("Server address", { 12, y, 200, 20 }, true);
        label ("Any OpenAI-compatible server, such as Ollama (ollama serve).", { 12, y + 48, w, 20 });
        y += 70;
    }
    if (k == "offline")
    {
        label ("A free AI that lives on this computer", { 12, y, w, 20 }, true);
        label ("It understands everyday sentences much better than the built-in helper, needs no account and has no limits. It works without internet once it is downloaded, and nothing you write leaves this PC.", { 12, y + 22, w, 54 });
        label (offlineState(), { 12, y + 84, w - 150, 40 });
        if (offline->downloading())
        {
            const auto bar = juce::Rectangle<int> (12, y + 126, w, 5).toFloat();
            g.setColour (colours::ink.withAlpha (.12f));
            g.fillRoundedRectangle (bar, 2.5f);
            g.setColour (mint);
            g.fillRoundedRectangle (bar.withWidth (std::max (5.f, bar.getWidth() * static_cast<float> (offline->progress()))), 2.5f);
        }
        label ("It needs about 4 GB of free memory while it is awake. The model is Qwen3.5 4B by the Qwen team, run by llama.cpp; both are free and open. It can be wrong: Undo is under every change.", { 12, y + 174, w, 54 });
        g.setColour (statusColour.isTransparent() ? colours::dim : statusColour);
        g.setFont (font (Face::interRegular, 13));
        g.drawFittedText (status, 12, y + 228, w, 20, juce::Justification::centredLeft, 1, 1.0f);
        return;
    }
    if (k != "builtin")
    {
        label ("Model", { 12, y, 200, 20 }, true);
        g.setColour (statusColour.isTransparent() ? colours::dim : statusColour);
        g.setFont (font (Face::interRegular, 13));
        g.drawFittedText (status, 12, y + 82, w, 24, juce::Justification::centredLeft, 2, 1.0f);
        y += 110;
    }
    if (k == "gemini" || k == "claude")
        label ("What is sent: your messages, the conversation so far and a summary of the project (tempo, channels, patterns, notes, mixer settings). Audio and files are not sent.",
               { 12, y, w, 38 });
}

void AssistantSettings::resized()
{
    const auto k = kind();
    const int w = getWidth() - 24;
    providerBox.setBounds (getWidth() - 12 - 280, 10, 280, 28);
    int y = 70;
    if (k == "gemini")
    {
        getKeyButton.setBounds (getWidth() - 12 - 200, y + 24, 200, 28);
        y += 120;
    }
    if (k == "claude")
    {
        consoleButton.setBounds (getWidth() - 12 - 200, y, 200, 28);
        y += 50;
    }
    if (k == "gemini" || k == "claude")
    {
        keyEdit.setBounds (12, y + 22, w - 200, 28);
        saveKeyButton.setBounds (w - 180, y + 22, 90, 28);
        removeButton.setBounds (w - 84, y + 22, 96, 28);
        y += 90;
    }
    if (k == "local")
    {
        urlEdit.setBounds (12, y + 20, w, 28);
        y += 70;
    }
    if (k == "offline")
    {
        for (auto* b : { &downloadButton, &forgetButton })
            b->setBounds (getWidth() - 12 - 130, y + 84, 130, 28);
        cardToggle.setBounds (8, y + 140, w, 26);
        return;
    }
    if (k != "builtin")
    {
        modelEdit.setBounds (12, y + 22, w - 160, 28);
        testButton.setBounds (w - 140, y + 22, 152, 28);
        y += 110;
    }
    if (k == "gemini" || k == "claude")
    {
        terms.setBounds (12, y + 42, 180, 22);
        privacy.setBounds (200, y + 42, 220, 22);
    }
}
} // namespace bb::ui
