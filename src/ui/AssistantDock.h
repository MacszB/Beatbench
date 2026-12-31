#pragma once

#include "assistant/Actions.h"
#include "assistant/SongFeel.h"
#include "assistant/OfflineAi.h"
#include "assistant/Prompt.h"
#include "assistant/Providers.h"
#include "model/ProjectState.h"
#include "ui/Theme.h"

#include <functional>
#include <memory>
#include <thread>

// The assistant dock on the right (index.html <aside id="assist">, assistant.js): the conversation,
// suggestion buttons, the message box with Send and Stop. With a provider set up (Settings >
// Assistant) messages go there; otherwise, or when a call fails, the built-in helper answers. Every
// reply that changed the project gets its own Undo button.
namespace bb::ui
{
// **bold**, `code`, lists and paragraphs, as the assistant writes them
juce::AttributedString markdown (const juce::String& text, juce::Colour ink, float size = 14);

class AssistantDock final : public juce::Component, private juce::Timer
{
public:
    static constexpr int width = 344;
    explicit AssistantDock (model::ProjectState& state);
    ~AssistantDock() override;

    std::function<void()> onClose, onSettings;
    std::function<std::unique_ptr<assistant::Provider>()> makeProvider; // null: the built-in helper
    std::function<juce::String()> providerName;                         // for the chip, without a request
    std::function<assistant::UiInfo()> uiInfo;
    std::function<juce::var (const juce::String&)> setting;
    std::function<void (const juce::String&, const juce::var&)> setSetting;
    std::function<void (const juce::Array<juce::var>& steps)> startTour;
    std::function<void (const juce::String& message)> toast;
    std::function<void()> pickSong; // a file to listen to
    std::function<void (const juce::String& channelId)> openVocal, openSampler;
    assistant::Hooks hooks; // the app's side of the actions

    void send (const juce::String& text);
    bool isBusy() const { return busy; }
    // a song to learn from: a file, or what the PC plays. Both on their own thread, so work can go on
    void hear (const juce::File& song);
    void listen();
    void stopListening();
    bool isHearing() const { return hearing; }
    void setDropHint (bool on); // a song is being dragged over the window
    void setTopSpace (int px); // room for the tutorial's card over the messages
    void refreshMode(); // after the provider or a setting changed
    juce::String lastReply() const; // for the self-tests
    void pressNext (int button);

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    struct Msg;
    class Bubble;
    void timerCallback() override;
    Bubble& add (bool user, const juce::String& text);
    void finish (Bubble& b, const juce::String& say, const juce::Array<juce::var>& acts, const juce::String& note, const juce::Array<juce::var>& sources);
    void startHearing (const juce::String& say, std::function<assistant::SongFeel (juce::String& problem)> work);
    bool offlineOn() const;
    bool graphicsCard() const;
    void askOffline (Bubble& b, const juce::String& text);
    void offlineFailed (int index, const juce::String& text, const assistant::ProviderError& e);
    void local (Bubble& b, const juce::String& text, const juce::String& note);
    void look() const;
    void layoutMessages();
    int topSpace = 0;
    void stop();
    void clear();
    void greet();

    model::ProjectState& state;
    std::vector<assistant::Message> hist;
    juce::OwnedArray<Bubble> bubbles;
    juce::Viewport view;
    juce::Component list;
    juce::OwnedArray<juce::TextButton> chips;
    juce::TextButton clearButton { "Clear" }, closeButton { juce::CharPointer_UTF8 ("\xc3\x97") }, sendButton { "Send" }, research { "Research: auto" }, songButton { "Song file" }, listenButton { "Listen" };
    juce::TextEditor input;
    juce::String mode, footer;
    bool busy = false, scrollDown = false;
    juce::Random random;

    // listening to a song, on its own thread
    std::thread listener;
    std::atomic<bool> stopHearing { false };
    std::atomic<double> heardSeconds { -1 };
    bool hearing = false, dropHint = false;
    juce::Component::SafePointer<juce::Component> hearingBubble;

    // the offline AI: what was said last and what came of it, for "a bit more"
    juce::SharedResourcePointer<assistant::OfflineAiHome> offline;
    juce::String before;
    bool askingOffline = false;

    // the request on its own thread; what it streams is picked up by the timer
    std::unique_ptr<assistant::Provider> provider;
    std::thread worker;
    juce::CriticalSection lock;
    juce::String partial;
    bool partialNew = false;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};
} // namespace bb::ui
