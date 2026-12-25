#pragma once

#include "model/SoundCatalog.h"

#include <juce_core/juce_core.h>

#include <optional>
#include <utility>

// The project model, ported line for line from the web app's core.js (lines 54-191).
// A project is a juce::var shaped exactly like the web app's B.S, so it reads and
// writes the same JSON. In these vars a JSON null is a void var and a JavaScript
// undefined is a missing property (see model/JsValue.h).
namespace bb::model
{
// B.nid: 8 random base-36 characters.
juce::String nid();

// B.mkCh(type, o): a channel playing sound `type` (unknown types play `lead`).
juce::var mkCh (const juce::String& type, const juce::var& overrides = {}, const SoundCatalog& sounds = SoundCatalog::builtIn());

// A channel's sound changed: its name becomes the new sound's, unless the user named the channel themself (ownName).
void renameToSound (juce::var& ch, const juce::String& sound);

// B.mkPat(name, len)
juce::var mkPat (const juce::String& name, double len = 16);

// B.applyGroove: a built-in groove as a new pattern (channels it needs are added), made current;
// with setTempo the tempo and swing become the groove's.
juce::var applyGroove (juce::var& S, const SoundCatalog::Groove& groove, bool setTempo = true, const SoundCatalog& sounds = SoundCatalog::builtIn());

// B.cell(p, id): the pattern's cell for channel `id`, created and sized to the pattern.
juce::var cell (const juce::var& pattern, const juce::String& channelId);

// B.VOX0 / B.voxFill / B.mkVocal: vocal channel settings; old settings keep their sound.
juce::var vox0();
juce::var voxFill (const juce::var& v = juce::var::undefined());
juce::var mkVocal (const juce::String& name = "Vocals");

// B.SMP0 / B.smpFill / B.mkSampler: sampler channel settings, clamped.
juce::var smp0();
juce::var smpFill (const juce::var& v = juce::var::undefined());
bool slicesKeepLength (const juce::var& sl); // native: a pitched slice lasts as long as before (the default)
juce::var mkSampler (const juce::var& sid = {}, const juce::String& name = "Sampler", const juce::var& overrides = {});
// An audio track (native): records an input of the audio interface (a guitar, keys, a line) as takes in
// the playlist, raw; input "1", "2" or "stereo"; arm: Record records it and you hear the input through
// its strip
juce::var mkAudio (const juce::String& name = "Audio");

// B.rootOf: the note a channel plays at its own pitch.
int rootOf (const juce::var& channel, const SoundCatalog& sounds = SoundCatalog::builtIn());

// B.valid / B.migrate: brings a project of any version to the current shape, in place.
// Returns the project, or a void var when it is not a Beatbench project.
bool valid (const juce::var& d);
juce::var migrate (const juce::var& d, const SoundCatalog& sounds = SoundCatalog::builtIn());

// B.demo / B.blank
juce::var demo (const SoundCatalog& sounds = SoundCatalog::builtIn());
juce::var blank (double patLen = 16, double newBpm = 120, const SoundCatalog& sounds = SoundCatalog::builtIn());

// A project file as the web app opens it (shell.js loadAny): either a bare project or a
// saved bundle {beatbench, project, takes, samples, presets, lib}. The bundle's other
// parts (vocal take and sample audio) are kept for the phases that use them.
struct ProjectFile
{
    juce::var project; // migrated
    juce::var bundle;  // the whole bundle without "project"; void for a bare project
};
juce::Result readProjectText (const juce::String& text, ProjectFile& result, const SoundCatalog& sounds = SoundCatalog::builtIn());

// JSON.stringify(B.S)
juce::String projectToJson (const juce::var& project);

// Song queries (core.js): finding things, clip lengths and the song's length in steps.
juce::var findById (const juce::var& list, const juce::var& id); // list.find(x => x.id == id)
juce::var pat (const juce::var& S, const juce::var& id);         // B.pat
juce::var curPat (const juce::var& S);                           // B.curPat
juce::var chan (const juce::var& S, const juce::var& id);        // B.chan
// native: a second channel that plays the same steps and notes with another sound, quieter; its notes `semitones`
// higher or lower. The new channel is selected. Void: no such channel or sound, or it can't be layered.
juce::var layerChannel (juce::var& S, const juce::var& ch, const juce::String& sound, int semitones = 0, const SoundCatalog& sounds = SoundCatalog::builtIn());
juce::String layerFor (const juce::String& sound); // a sound that usually goes well on top of it
juce::var take (const juce::var& S, const juce::var& id);        // B.take
double stepSec (const juce::var& S);                             // 60 / bpm / 4
bool clipOk (const juce::var& S, const juce::var& clip);
double clipSec (const juce::var& S, const juce::var& clip);      // audio clips, seconds
double clipLen (const juce::var& S, const juce::var& clip);      // steps
// rack.js localStep: where the current pattern is at song position pos (steps, with the fraction): pattern
// mode wraps it into the pattern; song mode finds the current pattern's clip under it. -1: not playing it.
double localPos (const juce::var& S, double pos);
double songLen (const juce::var& S);                             // steps, whole bars, at least 4 bars

// B.PR: a parameter's range, and B.autoAt: an automation lane's value (0..1) at a song
// step, or nullopt when it has no points.
std::pair<double, double> paramRange (const juce::String& key);
std::optional<double> autoAt (const juce::var& lane, double pos);
} // namespace bb::model
