#pragma once

#include <juce_core/juce_core.h>

// Secrets the app keeps for the user (the assistant's API keys), in the system's own store: Windows
// Credential Manager here (Linux: libsecret, Android: Keystore, later). Keys never go into project
// files, the settings, logs or crash reports.
namespace bb::platform
{
class KeyStore
{
public:
    virtual ~KeyStore() = default;
    virtual juce::String read (const juce::String& name) = 0; // empty when there is none
    virtual bool write (const juce::String& name, const juce::String& secret) = 0;
    virtual void remove (const juce::String& name) = 0;

    static KeyStore& system(); // the platform's store
};
} // namespace bb::platform
