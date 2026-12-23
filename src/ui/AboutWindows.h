#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// Help > About and the Licences window (plan: Licence compliance > In the app). The Licences window is
// built from the embedded THIRD_PARTY_NOTICES.txt, so it can never drift from what ships.
namespace bb::ui
{
void showAbout (juce::Component* parent);
void showLicences (juce::Component* parent);

inline const char* const discordInvite = "https://discord.gg/qKWFxNWgzs";
// Help > Report a problem: the form to fill in, then one button copies it and opens the Discord. Nothing is sent.
void showReport (juce::Component* parent, const juce::String& form, std::function<void()> onCopied);
} // namespace bb::ui
