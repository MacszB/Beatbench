#pragma once

#include "model/SoundCatalog.h"

#include <juce_core/juce_core.h>

#include <array>
#include <map>
#include <optional>
#include <vector>

// The automatic sidechain (shell.js B.asc, audio.js B.ascCurve / ascSources / ascTargets): one setting
// on the project (S.asc). When on, every hit of the trigger (the kicks, chosen channels, or a rhythm of
// its own) plays a curve that dips the targets' volume, each by its own depth, or only their lows or
// highs.
namespace bb::model
{
// B.asc: S.asc filled with its defaults (and older projects' settings brought up to date), in place.
// Returns S.asc itself: what is set on it is set in the project.
juce::var ascEnsure (juce::var& S);
// the same, on a copy (for reading)
juce::var ascOf (const juce::var& S);

using CurvePoints = std::vector<std::array<double, 3>>; // x 0..1, y = volume 0..1, tension
const std::map<juce::String, CurvePoints>& ascShapes();  // B.ASC_SHAPES
CurvePoints curvePoints (const juce::var& curve);
double ascBend (double u, double tension);               // B.ascBend
double ascCurve (const CurvePoints& pts, double x);      // B.ascCurve

bool isDrum (const juce::var& channel, const SoundCatalog& sounds = SoundCatalog::builtIn());
bool isKick (const juce::var& channel, const SoundCatalog& sounds = SoundCatalog::builtIn());

// a = ascOf(S)
juce::Array<juce::var> ascSources (const juce::var& S, const juce::var& a);           // trigger channels
std::optional<std::vector<double>> ascRhythm (const juce::var& S, const juce::var& a); // a rhythm instead of triggers
juce::Array<juce::var> ascCandidates (const juce::var& S, const juce::var& a);
bool ascIn (const juce::var& a, const juce::var& channel);
double ascDepth (const juce::var& a, const juce::var& channel);
juce::Array<juce::var> ascTargets (const juce::var& S, const juce::var& a);

// sidechain.js PRESETS (built in): {name, curve, shape, len, amt, band, xover?, rhythm?}
const juce::Array<juce::var>& ascPresets();
void ascApply (juce::var& a, const juce::var& preset);                       // B.ascApply (does not switch it on)
void ascOwn (juce::var& a, const juce::String& kind, const juce::String& id = {}); // B.ascOwn: autopilot leaves it alone
juce::String ascSummary (const juce::var& S);                                // B.ascSummary
void ascSmart (const juce::var& S, juce::var& a);                            // B.ascSmart: a depth from what each channel is
int ascFit (const juce::var& S, juce::var& a);                               // B.ascFit: the length to the usual gap; 0 = no hits
} // namespace bb::model
