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

// V.shiftCurve: semitones to shift each 10 ms frame (auto-tune, note edits, robot, vibrato, global pitch)
struct Tune { bool on = true; double speed = .045, amt = 1, human = .3, flex = 0, natvib = .6; };
struct ShiftFx { double pitch = 0, robot = 0, vib = 0, vibRate = 5.5; };
struct Edit { int a = 0, b = 0; double d = 0; };
struct Curve { std::vector<float> shift, target, note, center; };
// f0: Hz per frame (0 unvoiced), hop seconds; mask: the 12 pitch classes allowed
Curve shiftCurve (const std::vector<float>& f0, double hop, const Tune& tune, const std::array<bool, 12>& mask, const ShiftFx& fx, const std::vector<Edit>& edits);
struct Segment { int a, b; double n; };
std::vector<Segment> segments (const Curve& c); // V.segments
// V.psola: pitch (a curve of semitones per frame) and formants (a ratio) shifted, TD-PSOLA
std::vector<float> psola (const std::vector<float>& x, double sr, const std::vector<float>& f0, double hop, const std::vector<float>& shift, double formant = 1);
// vdsp.js rng: a seeded random source (the same settings give the same result)
struct Rng { uint32_t seed; double next() { seed = seed * 1664525u + 1013904223u; return seed / 4294967296.0; } };
// V.breaths: unpitched stretches between the silence and the singing (not within 60 ms of a note), turned down
std::vector<float> breaths (const std::vector<float>& x, double sr, const std::vector<float>& f0, const std::vector<float>& rms, double hop, double amt);
// V.whisper: the voice's tone with its pitch thrown away (random phases)
std::vector<float> whisper (const std::vector<float>& x);
// V.harmInterval: semitones to the harmony voice ('+3', '-5', '+8'...): a scale step away, or fixed
int harmInterval (double note, const juce::String& code, const std::array<bool, 12>& mask);
// V.vocoder: the voice's tone colour played by a synth following the tuned melody (hiss where unvoiced)
std::vector<float> vocoder (const std::vector<float>& y, double sr, const std::vector<float>& f0, double hop, const std::vector<float>& shift);

// V.process: the whole offline part of a vocal. Settings as ch.vox (tune, fx, harm, clean).
struct Harm { juce::String a = "off", b = "off"; double level = .55, width = .7, loose = .35; };
struct Fx { double pitch = 0, formant = 0, robot = 0, whisper = 0, vocoder = 0, octave = 0, octup = 0, vib = 0, vibRate = 5.5; };
struct Processed { std::vector<float> y, y2; Curve curve; }; // y2: the right side when harmonies are on
Processed process (std::vector<float> x, double sr, const std::vector<float>& f0, const std::vector<float>& rms, double hop, const Tune& tune, const Fx& fx,
                   const Harm& harm, bool cleanOn, double breath, const std::array<bool, 12>& mask, const std::vector<Edit>& edits);
bool neutral (const Tune& tune, const Fx& fx, const Harm& harm, bool cleanOn, double breath, bool hasEdits); // V.neutral
// V.detectKey: the key a vocal is in, from the notes it spends its time on (major and minor profiles);
// prefer: the song's key, chosen when it is a close second
struct Key { int key = 0; bool minor = false; double r = 0; };
std::optional<Key> detectKey (const std::vector<std::pair<std::vector<float>, std::vector<float>>>& tracks, std::optional<Key> prefer); // (f0, conf) per take
} // namespace bb::dsp::vdsp
