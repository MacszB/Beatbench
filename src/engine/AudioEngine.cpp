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

void AudioEngine::startRecording (int inputChannel)
{
    if (recRing.empty())
    {
        recRing.assign (48000 * 20, 0.0f); // 20 s of slack between the callback and the message thread
        recFifo.setTotalSize (static_cast<int> (recRing.size()));
    }
    recFifo.reset();
    recChannel = inputChannel;
    recording = true;
}

void AudioEngine::takeRecorded (std::vector<float>& out)
{
    int s1, n1, s2, n2;
    recFifo.prepareToRead (recFifo.getNumReady(), s1, n1, s2, n2);
    out.insert (out.end(), recRing.begin() + s1, recRing.begin() + s1 + n1);
    out.insert (out.end(), recRing.begin() + s2, recRing.begin() + s2 + n2);
    recFifo.finishedRead (n1 + n2);
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs,
                                                    float* const* outputChannelData,
                                                    int numOutputChannels,
                                                    int numSamples,
                                                    const juce::AudioIODeviceCallbackContext&)
{
    renderBlock (outputChannelData, numOutputChannels, numSamples);
    // the input: its level, and the recording
    float pk = 0;
    for (int c = 0; c < numInputs; ++c)
        if (inputs[c] != nullptr)
            for (int i = 0; i < numSamples; ++i)
                pk = std::max (pk, std::abs (inputs[c][i]));
    inputPeak.store (std::max (inputPeak.load (std::memory_order_relaxed), pk), std::memory_order_relaxed);
    if (recording.load (std::memory_order_acquire) && numInputs > 0)
    {
        int s1, n1, s2, n2;
        recFifo.prepareToWrite (numSamples, s1, n1, s2, n2);
        const int ch = recChannel.load();
        const auto at = [&] (int i)
        {
            if (ch >= 0 && ch < numInputs && inputs[ch] != nullptr)
                return inputs[ch][i];
            float v = 0;
            int k = 0;
            for (int c = 0; c < numInputs; ++c)
                if (inputs[c] != nullptr)
                {
                    v += inputs[c][i];
                    ++k;
                }
            return k > 0 ? v / static_cast<float> (k) : 0.0f;
        };
        for (int i = 0; i < n1; ++i)
            recRing[static_cast<size_t> (s1 + i)] = at (i);
        for (int i = 0; i < n2; ++i)
            recRing[static_cast<size_t> (s2 + i)] = at (n1 + i);
        recFifo.finishedWrite (n1 + n2);
        if (monitor.load (std::memory_order_relaxed))
            for (int c = 0; c < std::min (2, numOutputChannels); ++c)
                if (outputChannelData[c] != nullptr)
                    for (int i = 0; i < numSamples; ++i)
                        outputChannelData[c][i] += at (i);
    }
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
