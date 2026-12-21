#include "engine/AudioEngine.h"

#include "engine/LivePlayer.h"

#include <algorithm>
#include <cmath>

namespace bb
{
void AudioEngine::prepare (double newSampleRate) noexcept
{
    sampleRate.store (newSampleRate);
    tone.prepare (newSampleRate);
}

void AudioEngine::renderBlock (float* const* outputs, int numOutputs, int numSamples) noexcept
{
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            std::fill (outputs[ch], outputs[ch] + numSamples, 0.0f);

    const bool playTone = toneEnabled.load (std::memory_order_relaxed);
    if (playTone && ! toneWasEnabled)
        tone.reset(); // start each tone at phase 0, so it starts without a click
    toneWasEnabled = playTone;

    if (playTone)
        tone.addTo (outputs, numOutputs, numSamples);

    if (auto* player = live.load (std::memory_order_acquire))
    {
        player->read (outputs, numOutputs, numSamples);
        player->wake(); // it tops the buffer up now rather than at its next look
    }

    // the one-shot clip (a new one starts from its beginning)
    if (const auto* next = nextClip.load (std::memory_order_acquire); next != clip)
    {
        clip = next;
        clipPos = 0;
        fadeLeft = -1;
        fadeSeen = fadeRequest.load (std::memory_order_acquire); // a fade asked for before this clip is not for it
    }
    if (const int f = fadeRequest.load (std::memory_order_acquire); f != fadeSeen)
    {
        fadeSeen = f;
        if (clip != nullptr && fadeLeft < 0)
            fadeLeft = fadeLength;
    }
    if (clip != nullptr)
    {
        size_t n = std::min (static_cast<size_t> (numSamples), clip->left.size() - std::min (clipPos, clip->left.size()));
        if (fadeLeft >= 0)
            n = std::min (n, static_cast<size_t> (fadeLeft));
        for (int ch = 0; ch < numOutputs; ++ch)
            if (outputs[ch] != nullptr)
            {
                const auto& src = ch == 0 ? clip->left : clip->right;
                for (size_t i = 0; i < n; ++i)
                    outputs[ch][i] += src[clipPos + i] * (fadeLeft >= 0 ? static_cast<float> (fadeLeft - static_cast<int> (i)) / fadeLength : 1.0f);
            }
        clipPos += n;
        if (fadeLeft >= 0)
        {
            fadeLeft -= static_cast<int> (n);
            if (fadeLeft <= 0)
                clipPos = clip->left.size(); // faded out: done
        }
        clipPlayedShared.store (clipPos, std::memory_order_relaxed);
        clipPlaying.store (clipPos < clip->left.size(), std::memory_order_relaxed);
    }
    else
    {
        clipPlaying.store (false, std::memory_order_relaxed);
    }

    float peak = 0.0f;
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            for (int i = 0; i < numSamples; ++i)
                peak = std::max (peak, std::abs (outputs[ch][i]));

    outputPeak.store (peak, std::memory_order_relaxed);
}

void AudioEngine::playClip (std::shared_ptr<const Clip> newClip)
{
    nextClip.store (newClip.get(), std::memory_order_release);
    if (newClip != nullptr)
        clipPlaying.store (true);
    keepAlive.push_back (std::move (newClip));
    while (keepAlive.size() > 4) // the audio thread moves on within one block
        keepAlive.pop_front();
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const*, int,
                                                    float* const* outputChannelData,
                                                    int numOutputChannels,
                                                    int numSamples,
                                                    const juce::AudioIODeviceCallbackContext&)
{
    renderBlock (outputChannelData, numOutputChannels, numSamples);
}

void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    prepare (device != nullptr ? device->getCurrentSampleRate() : 48000.0);
    if (auto* player = live.load())
        player->prepare (getSampleRate()); // starts its render-ahead thread at this rate
    deviceRunning.store (true);
}

void AudioEngine::audioDeviceStopped()
{
    deviceRunning.store (false);
    outputPeak.store (0.0f);
}
} // namespace bb
