#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <functional>
#include <optional>
#include <vector>

// vdsp.js, ported: the vocal tools' offline signal processing. Part 1: noise clean-up (mains hum,
// rumble, a learned noise print, spectral noise reduction with a gate). Pitch tracking is in
// dsp/PitchTrack; auto-tune, PSOLA, harmonies, vocoder and whisper follow.
namespace bb::dsp::vdsp
{
// V.fft: radix-2 in place (n a power of two); inverse divides by n
void fft (std::vector<double>& re, std::vector<double>& im, bool inverse);
// short-time Fourier processing with sine windows (vdsp.js stft); fn edits bins 0..n/2 of each frame
std::vector<float> stft (const std::vector<float>& x, int n, int hop, const std::function<void (std::vector<double>& re, std::vector<double>& im, int frame)>& fn);
// RBJ biquads run forward and backward (no time shift): types "hp", "notch", else lowpass
std::array<double, 5> biq (const juce::String& type, double f, double q, double sr);
void filtfilt (std::vector<float>& x, const std::vector<std::array<double, 5>>& cs);

struct Hum { double base = 0; std::vector<int> hs; };
std::optional<Hum> findHum (const std::vector<float>& x, double sr, const std::vector<float>* pre);

struct NoiseProfile { int n = 2048; std::vector<double> psd; double conf = 1, db = -120; juce::String src; };
std::optional<NoiseProfile> noiseProfile (const std::vector<float>& x, double sr, const std::vector<float>* pre);

struct CleanOptions { double amt = .6, sens = .5, gate = 0, low = 0; juce::String hum = "auto"; };
std::vector<float> denoise (const std::vector<float>& x, double sr, const NoiseProfile& prof, const CleanOptions& o);

struct CleanInfo { double db = -120; juce::String src = "none"; double hum = 0; };
// V.clean: DC, low cut, hum notches, then noise reduction with the take's own noise print
std::vector<float> clean (const std::vector<float>& x, double sr, const std::vector<float>* pre, const CleanOptions& o, CleanInfo& info);
} // namespace bb::dsp::vdsp
