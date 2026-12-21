#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Help > About and the Licences window (plan: Licence compliance > In the app). The Licences window is
// built from the embedded THIRD_PARTY_NOTICES.txt, so it can never drift from what ships.
namespace bb::ui
{
void showAbout (juce::Component* parent);
void showLicences (juce::Component* parent);
} // namespace bb::ui
