#include "assistant/Lesson.h"

#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/SoundCatalog.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <regex>

namespace bb::assistant
{
namespace
{
using js::obj;
using String = juce::String;
using Actions = juce::Array<juce::var>;

struct Drum
{
    const char* sound;  // the example's sound, and which kind of sound it is
    const char* steps;  // one bar, 16 steps
    const char* say;    // how the genre uses it
};
struct Recipe
{
    const char *id, *title;
    const wchar_t* re;
    int lo, bpm, hi;
    double swing;
    const char *key, *scale;
    bool melodyFirst, sidechain;
    std::vector<Drum> drums; // kick, backbeat, hats, then extras
    const char *bass, *bassSteps, *bassSay;     // the example's sound, its rhythm over a bar
    const char *melody, *melodySay;             // the example's instrument
    std::vector<int> chords;                    // scale degrees over two bars
    const char *layer;                          // a second instrument
    const char *feel, *arrange;
};

const std::vector<Recipe>& recipes()
{
    static const std::vector<Recipe> r {
        { "trap", "Trap", L"\\b(trap|rage|atl|plugg|type beat)\\b", 130, 140, 160, 0, "F", "minor", true, false,
          { { "kick", "x------x-x------", "Trap kicks are sparse and land with the 808, so leave gaps." },
            { "clap", "--------x-------", "The tempo counts fast but the beat feels half as slow, so the clap lands once a bar, on beat 3 (step 9)." },
            { "hat", "x-x-x-x-x-x-x-x-", "Hats run on every other step. Rolls come next." },
            { "openhat", "-------------x--", "One open hat near the end of the bar leads back to the start." } },
          "808", "x------x-x------", "In trap the 808 is the bass and the punch at once. Let it follow the kick, one note at a time.",
          "bell-pluck", "Dark and simple: bells, plucks or a piano, a few notes that repeat.", { 0, 5 }, "strings-ensemble",
          "Half-time drums, busy hats, a heavy 808 and a dark, simple melody.", "Start with only the melody for 4 bars, then let the drums and 808 drop in together." },
        { "drill", "Drill", L"\\bdrill\\b", 138, 142, 146, 0, "C#", "minor", true, false,
          { { "kick", "x-----x---x-----", "Drill kicks are off the beat and leave room for the sliding 808." },
            { "snare", "------x-----x---", "The snare avoids the plain 2 and 4: one lands a little late, which gives drill its limp." },
            { "hat", "x--x--x-x--x--x-", "Hats go in threes (steps 1, 4, 7), not straight." },
            { "openhat", "--------------x-", "An open hat right at the end pulls into the next bar." } },
          "808", "x-----x---x-----", "Drill 808s slide. Let two notes touch, then use Glide in the piano roll so one bends into the next.",
          "real-grand", "Eerie piano, strings or bells, high up, with lots of space.", { 0, 5 }, "choir-pad",
          "Sliding 808s, hats in threes and a snare that never lands where you expect.", "Melody alone first, then the drums and 808 at once. Cut everything for one beat before the drop." },
        { "phonk", "Phonk", L"\\bphonk\\b", 120, 130, 160, 0, "F", "minor", false, true,
          { { "kick", "x--x--x---x-x---", "Phonk kicks are loud and restless." },
            { "clap", "----x-------x---", "Claps on beats 2 and 4 (steps 5 and 13)." },
            { "hat", "x-x-x-x-x-x-x-x-", "Straight hats keep it driving." },
            { "cowbell", "x-xx-x-xx-x-xx-x", "The cowbell is the sound of phonk. Later you can give it notes in the piano roll and make it the melody." } },
          "808", "x--x--x---x-x---", "A distorted 808 right under the kick. Turn up Drive in the mixer until it growls.",
          "lead", "A short, gritty riff that repeats, or a chopped vocal.", { 0, 6 }, "vox-chop",
          "Distorted 808, a cowbell riff and everything a bit too loud.", "Begin with the cowbell or the riff on its own, then bring everything in at once." },
        { "boombap", "Hip hop (boom bap)", L"\\b(boom.?bap|hip.?hop|rap|old.?school|90'?s)\\b", 84, 90, 96, .28, "D", "minor", true, false,
          { { "kick", "x-------x-x-----", "The boom: on beat 1, then a pair around beat 3." },
            { "snare", "----x-------x---", "The bap: a hard snare on beats 2 and 4 (steps 5 and 13)." },
            { "hat", "x-x-x-x-x-x-x-x-", "Eighth-note hats. The swing you add later makes them nod." } },
          "real-fbass", "x-----x-x-------", "A round bass guitar that answers the kick, not too many notes.",
          "real-rhodes", "Electric piano, jazz chords, or a sample chopped in the Sampler.", { 0, 3 }, "real-trumpet",
          "Dusty drums that swing, a warm bass and a jazzy loop.", "Let the loop play alone for a bar or two, then drop the drums in and keep it rolling. Take the drums out for one bar now and then." },
        { "lofi", "Lo-fi", L"\\b(lo.?fi|chill(ed|out)?|study|relax(ed|ing)?|mellow|laid.?back)\\b", 70, 82, 90, .32, "C", "major", true, false,
          { { "kick", "x------x--x-----", "A soft, lazy kick." },
            { "snare", "----x-------x---", "Snare or rim on beats 2 and 4 (steps 5 and 13), not too loud." },
            { "hat", "x-x-x-x-x-x-x-xx", "Quiet hats with uneven volumes." },
            { "shaker", "--x---x---x---x-", "A shaker between the beats fills it without getting busy." } },
          "real-fbass", "x-------x-------", "Long, quiet, low notes: just the root of each chord.",
          "real-rhodes", "Soft keys playing slow chords. Four-note chords (sevenths) sound the most lo-fi.", { 0, 5 }, "real-realflute",
          "Slow, swung, soft around the edges, with warm chords.", "Lo-fi hardly changes: bring the parts in one by one, and take the drums out for a few bars in the middle." },
        { "rnb", "R&B", L"\\b(r ?(&|n|and) ?b|rnb|neo.?soul|soul)\\b", 65, 74, 95, .2, "Eb", "minor", true, false,
          { { "kick", "x------x--x-----", "A deep kick that leaves room for the voice." },
            { "snare", "----x-------x---", "Snare, clap or snap on beats 2 and 4 (steps 5 and 13)." },
            { "hat", "x-x-x-xxx-x-x-x-", "Light hats with a small flutter in the middle." } },
          "bass", "x-----x---x-----", "A smooth bass or soft 808 that follows the chords.",
          "real-rhodes", "Lush keys: chords with four or five notes, slow and quiet.", { 3, 0 }, "pad",
          "Slow, smooth, rich chords, and space in the middle for a singer.", "Verse with keys, bass and a light beat; add the pad and more drums for the chorus." },
        { "house", "House", L"\\b(house|edm|dance|club|four on the floor|4 on the floor|party)\\b", 120, 124, 128, .06, "A", "minor", false, true,
          { { "kick", "x---x---x---x---", "House runs on a kick on every beat: steps 1, 5, 9 and 13. This is called four on the floor." },
            { "clap", "----x-------x---", "A clap on top of the second and fourth kick (steps 5 and 13)." },
            { "openhat", "--x---x---x---x-", "The open hat goes between the kicks (steps 3, 7, 11, 15). That is the bounce." },
            { "hat", "x-x-x-x-x-x-x-x-", "Quiet closed hats underneath keep it moving." } },
          "bass", "--x---x---x--xx-", "Put the bass between the kicks, so they never fight.",
          "real-grand", "Short, stabby piano or organ chords off the beat, or long pads.", { 0, 5 }, "pluck",
          "A steady kick, an open hat between the beats and a bass that bounces around them.", "Start with drums only for 8 bars, then the bass, then the chords. Take the kick out before the drop, and bring it back." },
        { "techno", "Techno", L"\\b(techno|warehouse|industrial|rave|acid)\\b", 125, 132, 145, 0, "A", "minor", false, true,
          { { "kick", "x---x---x---x---", "A hard kick on every beat: steps 1, 5, 9 and 13. It is the main sound, so take your time choosing." },
            { "rim", "---x---x---x--x-", "Techno often has no clap. A rim or a click off the beat does the job." },
            { "openhat", "--x---x---x---x-", "An open hat between the kicks (steps 3, 7, 11, 15)." } },
          "bass", "-xxx-xxx-xxx-xxx", "A low rumble on one note, on every step the kick isn't on.",
          "pluck", "One or two notes that repeat. In techno the sound changes, not the tune.", { 0, 0 }, "pad",
          "Hypnotic: a hard kick, a rolling low end and small changes over a long time.", "Add or remove one thing every 8 bars. Nothing should ever change all at once, except the kick dropping out." },
        { "trance", "Trance", L"\\b(trance|euro.?dance|hard.?style)\\b", 132, 138, 142, 0, "A", "minor", true, true,
          { { "kick", "x---x---x---x---", "A tight kick on every beat (steps 1, 5, 9, 13)." },
            { "clap", "----x-------x---", "A clap on beats 2 and 4 (steps 5 and 13)." },
            { "openhat", "--x---x---x---x-", "Open hats between the kicks." },
            { "hat", "xxxxxxxxxxxxxxxx", "Fast, quiet hats on every step for speed." } },
          "bass", "--xx--xx--xx--xx", "The rolling bass: two notes after every kick.",
          "lead", "Big, bright chords and a melody that climbs.", { 0, 5 }, "pad",
          "Fast, driving and emotional, with a long build and a big melody.", "Drums and bass, then a break with only chords and melody, then everything together." },
        { "dnb", "Drum and bass", L"\\b(d ?(&|n|and) ?b|dnb|drum (and|&|n|'n'?) bass|jungle|break.?beats?|breaks|liquid)\\b", 170, 174, 178, 0, "F", "minor", false, true,
          { { "kick", "x---------x-----", "Two kicks a bar: on step 1, and late, on step 11." },
            { "snare", "----x-------x---", "A big snare on beats 2 and 4 (steps 5 and 13) holds it all together." },
            { "hat", "x-x-x-x-x-x-x-x-", "Hats on every other step." },
            { "shaker", "-x-x-x-x-x-x-x-x", "A quiet shaker in the gaps makes it roll." } },
          "bass", "x---------x-----", "Long, heavy bass notes under fast drums.",
          "pad", "Wide pads or a soft piano, moving much slower than the drums.", { 0, 5 }, "pluck",
          "Very fast drums, slow deep bass, and atmosphere above them.", "Start with the pads, let the drums build up, then drop drums and bass together." },
        { "ukg", "UK garage", L"\\b(uk ?g|garage|2.?step|two.?step)\\b", 128, 132, 136, .3, "G", "minor", false, true,
          { { "kick", "x---------x-----", "2-step skips the kick on beats 2 and 3, which makes you move." },
            { "clap", "----x-------x---", "Claps on beats 2 and 4 (steps 5 and 13)." },
            { "hat", "--x---x---x---x-", "Hats between the beats, with a lot of swing." },
            { "rim", "---x--x----x--x-", "Little rim hits fill the skips." } },
          "bass", "x--x------x---x-", "A round bass that skips around the kick.",
          "real-organ", "Short organ or piano stabs, or a chopped vocal.", { 0, 3 }, "vox-chop",
          "Shuffled, skippy drums with a warm, bouncy bass.", "Drums first, bass after 8 bars, then the stabs. A chopped vocal is a good hook." },
        { "jersey", "Jersey club", L"\\bjersey\\b", 134, 140, 150, 0, "C", "minor", false, false,
          { { "kick", "x---x---x--x--x-", "The Jersey kick: two steady hits, then a triplet (steps 9, 12, 15)." },
            { "clap", "----x-------x---", "Claps on beats 2 and 4 (steps 5 and 13)." },
            { "hat", "--x---x---x---x-", "Hats between the beats." } },
          "808", "x-------x--x--x-", "Bass notes on the kicks, short and punchy.",
          "vox-chop", "Chopped vocals are the melody here. A pluck or bell works too.", { 0, 5 }, "pluck",
          "That triplet kick, chopped vocals, and energy.", "Get to the kick pattern fast. Drop it out for a bar and bring it back often." },
        { "reggaeton", "Reggaeton", L"\\b(reggaeton|dembow|latin|perreo|dancehall|moombahton)\\b", 88, 96, 102, 0, "A", "minor", true, false,
          { { "kick", "x---x---x---x---", "A kick on every beat (steps 1, 5, 9, 13)." },
            { "snare", "---x--x----x--x-", "This snare is the dembow: steps 4, 7, 12 and 15. It is what makes it reggaeton." },
            { "hat", "x-x-x-x-x-x-x-x-", "Light hats on every other step." } },
          "bass", "x-----x-x-----x-", "A deep bass that leans on the kick and the dembow.",
          "pluck", "A catchy pluck, guitar or marimba, only a few notes.", { 0, 5 }, "pad",
          "The dembow rhythm, a deep bass and a hook you can hum.", "Hook alone, then the dembow comes in. Drop the drums for a bar before each chorus." },
        { "afro", "Afrobeats", L"\\b(afro.?beats?|afro)\\b", 98, 104, 112, .12, "D", "minor", true, false,
          { { "kick", "x--x---x--x-----", "The kick dances around the beat." },
            { "clap", "----x-------x---", "A clap or snap on beats 2 and 4, fairly quiet." },
            { "shaker", "x-xxx-xxx-xxx-xx", "The shaker carries the groove, so give it uneven volumes." },
            { "rim", "---x--x----x--x-", "A rim or wood block plays a little rhythm of its own." } },
          "bass", "x--x------x-----", "A warm log drum or bass, few notes, with space.",
          "real-mbira", "Kalimba, guitar or plucks: short notes that answer each other.", { 0, 3 }, "real-realflute",
          "Light, dancing percussion and a warm, happy melody.", "Shaker and melody first, then the kick and bass. Swap one percussion sound for the second half." },
        { "amapiano", "Amapiano", L"\\b(amapiano|log drum)\\b", 108, 112, 116, .12, "F", "minor", false, false,
          { { "kick", "x---x---x---x---", "A soft kick on every beat." },
            { "clap", "----x-------x---", "A light clap or snap on beats 2 and 4." },
            { "shaker", "xxxxxxxxxxxxxxxx", "The shaker never stops. Make every other hit quieter." },
            { "rim", "--x--x----x--x--", "Rim hits off the beat." } },
          "log-drum", "---x--x---x--x--", "The log drum is the star: a bass that jumps between the beats.",
          "real-rhodes", "Jazzy keys, slow chords, plenty of air.", { 0, 3 }, "pad",
          "Endless shaker, jazzy keys and the log drum.", "Take your time: shaker and keys for 8 bars, then let the log drum in." },
        { "pop", "Pop", L"\\bpop\\b", 95, 112, 125, 0, "C", "major", true, true,
          { { "kick", "x-----x-x-------", "A simple kick that supports the song." },
            { "clap", "----x-------x---", "Clap or snare on beats 2 and 4 (steps 5 and 13)." },
            { "hat", "x-x-x-x-x-x-x-x-", "Steady hats." } },
          "bass", "x-----x-x-----x-", "Play the root of each chord, with the kick.",
          "real-grand", "Four chords, played clearly. Piano, guitar or a soft synth.", { 0, 4, 5, 3 }, "pluck",
          "Four good chords, a clear beat and a hook.", "Verse: chords and a light beat. Chorus: everything, plus the layer. Then verse again." },
        { "synthwave", "Synthwave", L"\\b(synth.?wave|retro.?wave|80'?s|eighties)\\b", 84, 100, 118, 0, "A", "minor", true, true,
          { { "kick", "x---x---x---x---", "A solid kick on every beat." },
            { "snare", "----x-------x---", "A big snare on beats 2 and 4 (steps 5 and 13). Give it reverb." },
            { "hat", "xxxxxxxxxxxxxxxx", "Hats like a machine, on every step." } },
          "bass", "xxxxxxxxxxxxxxxx", "The driving bass: the same note on every step, changing with the chord.",
          "pad", "Warm, wide synth chords, and a lead on top.", { 0, 5, 2, 6 }, "lead",
          "Driving bass, wide pads and a big snare: night, neon, a fast car.", "Bass alone, then drums, then the pads. Save the lead for later." },
        { "dubstep", "Dubstep", L"\\bdub.?step\\b", 138, 140, 145, 0, "F", "minor", true, true,
          { { "kick", "x-----x---x-----", "Few kicks, very heavy." },
            { "snare", "--------x-------", "It feels half as fast: one huge snare a bar, on beat 3 (step 9)." },
            { "hat", "x-x-x-xxx-x-x-x-", "Hats keep the speed up between the big hits." } },
          "bass", "x---x-xxx---x-x-", "The wobble. Try the Drive knob, and the filter if you use a sample.",
          "pad", "A dark pad or piano for the intro; the bass is the tune in the drop.", { 0, 5 }, "lead",
          "Half-time drums and a bass that talks.", "A calm intro, a build with faster drums, one beat of silence, then the drop." },
        { "hyperpop", "Hyperpop", L"\\b(hyper.?pop|glitch.?core)\\b", 140, 160, 175, 0, "E", "major", true, true,
          { { "kick", "x--x--x-x--x--x-", "Fast, clipped kicks." },
            { "clap", "----x-------x---", "Claps on beats 2 and 4 (steps 5 and 13)." },
            { "hat", "xxx-xxx-xxx-xxxx", "Hats that nearly never stop." } },
          "808", "x--x--x-x--x--x-", "A distorted 808 with the kick.",
          "lead", "Bright, shiny and a bit too sweet: bells and saw leads, high up.", { 3, 4, 5, 0 }, "bell-pluck",
          "Pop turned up too far: fast, shiny, distorted.", "Short sections and sudden changes. Drop everything but the melody without warning." },
        { "disco", "Disco", L"\\b(disco|nu.?disco|funk(y)?)\\b", 110, 118, 126, 0, "E", "minor", false, false,
          { { "kick", "x---x---x---x---", "A kick on every beat (steps 1, 5, 9, 13)." },
            { "clap", "----x-------x---", "Clap and snare on beats 2 and 4 (steps 5 and 13)." },
            { "openhat", "--x---x---x---x-", "The open hat between the kicks is the disco sound." },
            { "hat", "xx-xxx-xxx-xxx-x", "Busy closed hats around it." } },
          "real-fbass", "x-x-x-xxx-x-x-xx", "A bass guitar that jumps between a note and the same note an octave up.",
          "real-clean", "Short, choppy guitar chords off the beat, or strings.", { 0, 3 }, "real-violins",
          "A band on a dance floor: octave bass, choppy guitar, strings.", "Bring the band in one at a time. A break with only drums and bass works every time." },
        { "rock", "Rock", L"\\b(rock|punk|indie|alternative|grunge|metal)\\b", 100, 124, 160, 0, "E", "minor", true, false,
          { { "real-kick", "x-------x-x-----", "Kick on beat 1 and around beat 3. Real drums (Organic in the browser) fit best." },
            { "real-snare", "----x-------x---", "Snare on beats 2 and 4 (steps 5 and 13), loud." },
            { "real-hat", "x-x-x-x-x-x-x-x-", "Eighth-note hats or ride." },
            { "real-crash", "x---------------", "A crash on the first step, only when a new part starts." } },
          "real-fbass", "x-x-x-x-x-x-x-x-", "The bass follows the guitar: the root note, in eighths.",
          "real-clean", "Guitar chords. You can record your own: + Add channel, Audio track.", { 0, 5, 2, 6 }, "real-organ",
          "Live drums, bass and guitar playing together.", "Guitar alone, then the band. Quiet verse, loud chorus." },
    };
    return r;
}

const Recipe& recipeOf (const String& id)
{
    for (auto& r : recipes())
        if (id == r.id)
            return r;
    return recipes().front();
}

// ---------------------------------------------------------------------------
// finding things in the project
const model::SoundInfo* soundOf (const juce::var& ch) { return model::SoundCatalog::builtIn().find (js::get (ch, "type").toString()); }

using Cats = juce::StringArray;
const Cats& melodic()
{
    static const Cats c { "Leads", "Pads", "Keys", "Plucks", "Mallets & Bells", "Strings & Brass", "Chords & Stabs", "Vox" };
    return c;
}
const Cats& lows()
{
    static const Cats c { "808s", "Bass" };
    return c;
}
// the kinds of sound that can stand in for one (a snare for a clap)
Cats like (const String& cat)
{
    if (cat == "Snares" || cat == "Claps" || cat == "Rims & Snaps")
        return { "Snares", "Claps", "Rims & Snaps" };
    if (cat == "Open Hats" || cat == "Cymbals")
        return { "Open Hats", "Cymbals" };
    return { cat };
}
bool isOne (const juce::var& ch, const Cats& cats)
{
    if (const auto* s = soundOf (ch))
        return cats.contains (s->id == "log-drum" ? juce::String ("Bass") : s->cat); // (the log drum is a bass)
    // a sound of the user's own (or a plug-in): by its name; without a drum or bass name it can be the melody
    const auto type = js::get (ch, "type").toString();
    if (type == "vocal" || type == "audio")
        return false;
    const auto name = js::get (ch, "name").toString().toLowerCase();
    static const std::vector<std::pair<const char*, const char*>> words { { "kick", "Kicks" }, { "808", "808s" }, { "snare", "Snares" }, { "clap", "Claps" }, { "snap", "Rims & Snaps" }, { "rim", "Rims & Snaps" },
                                                                          { "open", "Open Hats" }, { "hat", "Hats" }, { "crash", "Cymbals" }, { "ride", "Cymbals" }, { "cymbal", "Cymbals" }, { "tom", "Toms" },
                                                                          { "perc", "Percussion" }, { "shaker", "Percussion" }, { "bell", "Mallets & Bells" }, { "bass", "Bass" }, { "drum", "Percussion" } };
    for (auto& [w, cat] : words)
        if (name.contains (w))
            return cats.contains (cat);
    return cats == melodic();
}

int hits (const juce::var& pattern, const juce::var& ch) // steps and notes it has in a pattern
{
    const auto cell = js::get (js::get (pattern, "data"), js::get (ch, "id").toString().toRawUTF8());
    int n = js::get (cell, "notes").size();
    const auto steps = js::get (cell, "steps");
    const int len = static_cast<int> (js::toNumber (js::get (pattern, "len")));
    for (int i = 0; i < std::min (len, steps.size()); ++i)
        n += js::toNumber (steps[i]) > 0 ? 1 : 0;
    return n;
}
int hits (const juce::var& S, const juce::var& pattern, const Cats& cats)
{
    int n = 0;
    if (auto* cs = js::get (S, "channels").getArray())
        for (auto& c : *cs)
            if (isOne (c, cats))
                n += hits (pattern, c);
    return n;
}
// the channel for a job: the selected one if it can do it, else one that plays here, else the newest
juce::var channelFor (const juce::var& S, const Cats& cats)
{
    juce::var best;
    const auto sel = js::get (S, "sel").toString();
    const auto p = model::curPat (S);
    int score = -1;
    if (auto* cs = js::get (S, "channels").getArray())
        for (auto& c : *cs)
            if (isOne (c, cats))
            {
                const int now = js::get (c, "id").toString() == sel ? 2 : hits (p, c) > 0 ? 1 : 0;
                if (now >= score)
                {
                    score = now;
                    best = c;
                }
            }
    return best;
}
String idOf (const juce::var& ch) { return js::get (ch, "id").toString(); }

const std::vector<int>& stepsOfScale (const juce::var& S, const Recipe& r)
{
    const auto* s = model::scaleSteps (js::get (S, "scale").toString());
    if (s == nullptr || s->size() < 5)
        s = model::scaleSteps (r.scale);
    return *s;
}
int keyOf (const juce::var& S, const Recipe& r)
{
    const auto sc = js::get (S, "scale").toString();
    if (sc.isEmpty() || sc == "off" || model::scaleSteps (sc) == nullptr)
        return *model::keyIndex (String (r.key));
    return static_cast<int> (js::toNumber (js::get (S, "key"))) % 12;
}
int degree (const juce::var& S, const Recipe& r, int d) // semitones above the key's root
{
    const auto& sc = stepsOfScale (S, r);
    const int n = static_cast<int> (sc.size());
    return sc[static_cast<size_t> (d % n)] + 12 * (d / n);
}
juce::var note (int p, double s, double l, double v) { return juce::Array<juce::var> { p, s, l, v }; }

// the genre's chords over two bars, as notes around middle C, in the project's key
juce::Array<juce::var> chordNotes (const juce::var& S, const Recipe& r)
{
    juce::Array<juce::var> out;
    const double each = 32.0 / static_cast<double> (r.chords.size());
    const int key = keyOf (S, r);
    for (size_t i = 0; i < r.chords.size(); ++i)
        for (int k = 0; k < 3; ++k)
        {
            int p = 48 + key + degree (S, r, r.chords[i] + 2 * k);
            while (p >= 72)
                p -= 12;
            out.add (note (p, static_cast<double> (i) * each, each, .75));
        }
    return out;
}
// the root of each chord, low, in the genre's rhythm
juce::Array<juce::var> bassNotes (const juce::var& S, const Recipe& r)
{
    juce::Array<juce::var> out;
    const double each = 32.0 / static_cast<double> (r.chords.size());
    const String steps (r.bassSteps);
    for (int s = 0; s < 32; ++s)
        if (steps[s % 16] == 'x')
        {
            int end = s + 1;
            while (end < 32 && steps[end % 16] != 'x' && end - s < 8)
                ++end;
            int p = 36 + (keyOf (S, r) + degree (S, r, r.chords[static_cast<size_t> (s / each)])) % 12;
            out.add (note (p > 43 ? p - 12 : p, s, end - s, .9));
        }
    return out;
}
String chordName (const juce::var& S, const Recipe& r, size_t i)
{
    juce::StringArray n;
    for (int k = 0; k < 3; ++k)
        n.add (model::noteNames()[static_cast<size_t> ((keyOf (S, r) + degree (S, r, r.chords[i] + 2 * k)) % 12)]);
    return n.joinIntoString (", ");
}
// "roll-notes:p,s,l;p,s,l": where the example's notes go, outlined in the piano roll
String notesTarget (const juce::Array<juce::var>& notes)
{
    juce::StringArray t;
    for (auto& n : notes)
        t.add (n[0].toString() + "," + n[1].toString() + "," + n[2].toString());
    return "roll-notes:" + t.joinIntoString (";");
}
// (with another channel in the piano roll: the name to click first)
String rollTarget (const juce::var& S, const Cats& cats, const juce::Array<juce::var>& notes)
{
    if (const auto c = channelFor (S, cats); js::truthy (c) && ! isOne (model::chan (S, js::get (S, "sel")), cats))
        return "rack-name:" + idOf (c);
    return notesTarget (notes);
}
String stepList (const String& steps)
{
    juce::StringArray a;
    for (int i = 0; i < steps.length(); ++i)
        if (steps[i] == 'x')
            a.add (String (i + 1));
    if (a.size() > 8)
        return "nearly every step";
    const auto last = a[a.size() - 1];
    a.remove (a.size() - 1);
    return (a.isEmpty() ? "step " : "steps ") + a.joinIntoString (", ") + (a.isEmpty() ? "" : " and ") + last;
}
std::vector<juce::var> clipsOf (const juce::var& S)
{
    std::vector<juce::var> out;
    if (auto* c = js::get (S, "clips").getArray())
        for (auto& k : *c)
            if (js::truthy (js::get (k, "p")))
                out.push_back (k);
    return out;
}
const Cats& drumCats()
{
    static const Cats c { "Kicks", "Snares", "Claps", "Rims & Snaps", "Hats", "Open Hats", "Cymbals", "Toms", "Percussion" };
    return c;
}
int content (const juce::var& S, const juce::var& p)
{
    int n = 0;
    if (auto* cs = js::get (S, "channels").getArray())
        for (auto& c : *cs)
            n += hits (p, c);
    return n;
}
// a pattern without drums, for the intro
juce::var quietPattern (const juce::var& S)
{
    if (auto* ps = js::get (S, "patterns").getArray())
        for (auto& p : *ps)
            if (content (S, p) > 0 && hits (S, p, drumCats()) == 0)
                return p;
    return {};
}
juce::var fullPattern (const juce::var& S)
{
    juce::var best;
    int most = 0;
    if (auto* ps = js::get (S, "patterns").getArray())
        for (auto& p : *ps)
            if (const int n = hits (S, p, drumCats()) > 0 ? content (S, p) : 0; n > most)
            {
                most = n;
                best = p;
            }
    return best;
}

std::function<String (const juce::var&)> at (const String& id)
{
    return [id] (const juce::var&) { return id; };
}
Actions one (const juce::var& a) { return { a }; }
String categoryOf (const String& sound)
{
    const auto* s = model::SoundCatalog::builtIn().find (model::findSound (sound));
    return s != nullptr ? s->cat : String ("Kicks");
}

LessonPart press (const String& text)
{
    return { text, at ("play"), [] (const juce::var&, const LessonUi& u) { return u.playing; }, [] (const juce::var&) { return one (obj ({ { "do", "play" } })); }, {} };
}

// choosing a sound of a kind in the browser
LessonPart choose (const String& text, const Cats& cats, const String& example, const String& folder)
{
    LessonPart p;
    p.text = text;
    p.target = at ("browser-cat:" + folder);
    p.choice = [cats] (const juce::var& S)
    {
        juce::StringArray t;
        if (auto* cs = js::get (S, "channels").getArray())
            for (auto& c : *cs)
                if (isOne (c, cats))
                    t.add (idOf (c) + js::get (c, "type").toString() + js::get (js::get (c, "smp"), "sid").toString());
        return t.joinIntoString ("|");
    };
    p.example = [cats, example] (const juce::var& S)
    {
        const auto id = model::findSound (example);
        const auto c = channelFor (S, cats);
        const auto type = js::get (c, "type").toString();
        if (! js::truthy (c))
            return one (obj ({ { "do", "addChannel" }, { "sound", id } }));
        if (type == id || type == "sampler" || type == "vst3") // (it is there, or it is the user's own)
            return one (obj ({ { "do", "select" }, { "channel", idOf (c) } }));
        return one (obj ({ { "do", "sound" }, { "channel", idOf (c) }, { "sound", id } }));
    };
    return p;
}

LessonPart placeSteps (const Drum& d, const Cats& cats)
{
    const String steps (d.steps);
    LessonPart p;
    p.text = "Click squares in its row to place hits; right-click removes one. Try **" + stepList (steps) + "** (outlined), or your own idea.";
    p.target = [cats, steps] (const juce::var& S)
    {
        const auto c = channelFor (S, cats);
        if (! js::truthy (c))
            return String ("rack-pattern");
        juce::StringArray cells;
        const int len = static_cast<int> (js::toNumber (js::get (model::curPat (S), "len")));
        for (int i = 0; i < len; ++i)
            if (steps[i % 16] == 'x')
                cells.add (String (i));
        return "rack-cells:" + idOf (c) + ":" + cells.joinIntoString (",");
    };
    const int need = std::min (2, steps.length() - steps.removeCharacters ("x").length());
    p.done = [cats, need] (const juce::var& S, const LessonUi&) { return hits (S, model::curPat (S), cats) >= need; };
    p.example = [cats, steps] (const juce::var& S)
    {
        const auto c = channelFor (S, cats);
        const int len = static_cast<int> (js::toNumber (js::get (model::curPat (S), "len")));
        return one (obj ({ { "do", "steps" }, { "channel", js::truthy (c) ? idOf (c) : String ("kick") }, { "steps", String::repeatedString (steps, std::max (1, len / 16)) } }));
    };
    return p;
}

// ---------------------------------------------------------------------------
// the steps
void ready (Lesson& L, const Recipe& r)
{
    LessonStep s { "Get ready", String (r.feel) + " You will build it in one pattern first, then turn that into a song.", {} };
    s.parts.push_back ({ "Start clean: click **Project** and pick **New empty project**. Or keep this project and press **New** at the top of the channel rack for an empty pattern.", at ("project"),
                         [] (const juce::var& S, const LessonUi&) { return content (S, model::curPat (S)) == 0; },
                         [r] (const juce::var&) { return one (obj ({ { "do", "newPattern" }, { "name", String (r.title).upToFirstOccurrenceOf (" (", false, false) + " beat" }, { "length", 32 } })); }, {} });
    s.parts.push_back ({ "Open the **channel rack** with this button (or F6). Every sound in your beat gets a row there.", at ("btn-rack"), [] (const juce::var&, const LessonUi& u) { return u.open.count ("rack") > 0; },
                         [] (const juce::var&) { return one (obj ({ { "do", "open" }, { "window", "rack" } })); }, {} });
    s.parts.push_back ({ "Set the pattern's length to **2 bars** here. A bar is 16 squares: 4 beats of 4 steps.", at ("rack-length"),
                         [] (const juce::var& S, const LessonUi&) { return js::toNumber (js::get (model::curPat (S), "len")) >= 32; },
                         [] (const juce::var&) { return one (obj ({ { "do", "patternLength" }, { "length", 32 } })); }, {} });
    L.steps.push_back (std::move (s));
}
void tempo (Lesson& L, const Recipe& r)
{
    LessonStep s { "Set the speed", String (r.title) + " usually sits between " + String (r.lo) + " and " + String (r.hi) + " BPM (beats per minute).", {} };
    s.parts.push_back ({ "Drag the tempo number up or down, or double-click it and type **" + String (r.bpm) + "**.", at ("tempo"),
                         [lo = r.lo, hi = r.hi] (const juce::var& S, const LessonUi&) { const double b = js::toNumber (js::get (S, "bpm")); return b >= lo && b <= hi; },
                         [b = r.bpm] (const juce::var&) { return one (obj ({ { "do", "tempo" }, { "bpm", b } })); }, {} });
    L.steps.push_back (std::move (s));
}
void key (Lesson& L, const Recipe& r)
{
    const String scale (r.scale);
    LessonStep s { "Pick a key", "A key is a set of notes that sound good together. " + String (scale == "major" ? "Major keys sound bright, minor keys sound darker." : "Minor keys sound darker, major keys sound bright.")
                                     + " " + String (r.title) + " is often in " + r.key + " " + scale + ".", {} };
    s.parts.push_back ({ "Open the **piano roll** with this button (or F7). This is where you write melodies.", at ("btn-roll"), [] (const juce::var&, const LessonUi& u) { return u.open.count ("roll") > 0; },
                         [] (const juce::var&) { return one (obj ({ { "do", "open" }, { "window", "roll" } })); }, {} });
    s.parts.push_back ({ "Press **Key** and choose one, for example **" + String (r.key) + "** and **" + scale + "**. The rows in the key light up: stay on those and you can't hit a wrong note.", at ("roll-key"),
                         [] (const juce::var& S, const LessonUi&) { const auto sc = js::get (S, "scale").toString(); return sc.isNotEmpty() && sc != "off"; },
                         [r] (const juce::var&) { return one (obj ({ { "do", "scale" }, { "key", String (r.key) }, { "scale", String (r.scale) } })); }, {} });
    L.steps.push_back (std::move (s));
}
void drums (Lesson& L, const Recipe& r)
{
    Cats taken; // (a clap the user has must not tick off "add the rim" too: each kind of sound counts for one step)
    for (auto& d : r.drums)
        taken.add (categoryOf (d.sound));
    for (size_t i = 0; i < r.drums.size(); ++i)
    {
        const auto& d = r.drums[i];
        const auto cat = categoryOf (d.sound);
        Cats cats { cat };
        for (auto& c : like (cat))
            if (! taken.contains (c))
            {
                cats.add (c);
                taken.add (c);
            }
        const auto* info = model::SoundCatalog::builtIn().find (model::findSound (d.sound));
        String noun = cat == "Kicks" ? "kick" : cat == "Snares" ? "snare" : cat == "Claps" ? "clap" : cat == "Rims & Snaps" ? "rim" : cat == "Hats" ? "hi-hat" : cat == "Open Hats" ? "open hat"
                    : cat == "Cymbals" ? "crash" : info != nullptr ? info->name.toLowerCase() : String ("percussion");
        LessonStep s { "Add the " + noun, d.say, {} };
        s.parts.push_back (choose (i == 0 ? "Open **" + cat + "** in the browser and click sounds to hear them. Drag the one you like onto the channel rack (onto a row swaps its sound). Happy with the one you have? Click this line."
                                          : "Pick a sound from **" + cat + "** and drag it onto the channel rack, or click this line to keep the one you have.",
                                   cats, d.sound, cat));
        s.parts.push_back (placeSteps (d, cats));
        if (i == 0)
            s.parts.push_back (press ("Press **Space** or the play button to hear it loop. Leave it playing while you work."));
        L.steps.push_back (std::move (s));
    }
}
void feelStep (Lesson& L, const Recipe& r)
{
    const Cats hats { "Hats", "Open Hats", "Percussion", "Cymbals" };
    LessonStep s { "Make it feel human", "When every hit is just as loud and exactly on time it sounds like a machine. Real drummers vary.", {} };
    s.parts.push_back ({ "Hold the mouse over a lit hat square and **scroll** to change how loud it is. Make some of them quieter.",
                         [hats] (const juce::var& S) { const auto c = channelFor (S, hats); return js::truthy (c) ? "rack-row:" + idOf (c) : String ("rack-pattern"); },
                         [] (const juce::var& S, const LessonUi&)
                         {
                             const auto p = model::curPat (S);
                             if (auto* cs = js::get (S, "channels").getArray())
                                 for (auto& c : *cs)
                                     if (isOne (c, drumCats()))
                                     {
                                         std::set<int> loud;
                                         const auto cell = js::get (js::get (p, "data"), idOf (c).toRawUTF8());
                                         const auto steps = js::get (cell, "steps"), notes = js::get (cell, "notes");
                                         for (int i = 0; i < steps.size(); ++i)
                                             if (const double v = js::toNumber (steps[i]); v > 0)
                                                 loud.insert (juce::roundToInt (v * 20));
                                         for (int i = 0; i < notes.size(); ++i)
                                             loud.insert (juce::roundToInt (js::toNumber (js::get (notes[i], "v")) * 20));
                                         if (loud.size() > 1)
                                             return true;
                                     }
                             return false;
                         },
                         [hats] (const juce::var& S)
                         {
                             // every second hit softer
                             auto c = channelFor (S, hats);
                             if (! js::truthy (c))
                                 c = channelFor (S, drumCats());
                             const auto steps = js::get (js::get (js::get (model::curPat (S), "data"), idOf (c).toRawUTF8()), "steps");
                             String t;
                             int n = 0;
                             for (int i = 0; i < steps.size(); ++i)
                                 t << (js::toNumber (steps[i]) > 0 ? (n++ % 2 == 0 ? "x" : "5") : "-");
                             return one (obj ({ { "do", "steps" }, { "channel", idOf (c) }, { "steps", t } }));
                         }, {} });
    if (r.swing >= .1)
        s.parts.push_back ({ "Turn up the **swing** knob to about **" + String (juce::roundToInt (r.swing * 100)) + "%**. Every other step comes a little late, and it starts to nod.", at ("rack-swing"),
                             [] (const juce::var& S, const LessonUi&) { return js::toNumber (js::get (S, "swing")) >= .05; },
                             [v = r.swing] (const juce::var&) { return one (obj ({ { "do", "swing" }, { "amount", v } })); }, {} });
    if (String (r.id) == "trap" || String (r.id) == "drill" || String (r.id) == "hyperpop")
        s.parts.push_back ({ "Optional: a **hat roll**. Double-click the hat's name to open it in the piano roll, hold Alt and place a few very short notes close together near the end. Click this line when you are done.",
                             [hats] (const juce::var& S) { const auto c = channelFor (S, { "Hats" }); juce::ignoreUnused (hats); return js::truthy (c) ? "rack-name:" + idOf (c) : String ("rack-pattern"); }, {},
                             [] (const juce::var& S)
                             {
                                 const auto c = channelFor (S, { "Hats" });
                                 Actions a;
                                 if (! js::truthy (c))
                                     return a;
                                 juce::Array<juce::var> n;
                                 for (int i = 0; i < 6; ++i)
                                     n.add (note (60, 28 + i * .5, .5, .45 + i * .09));
                                 a.add (obj ({ { "do", "notes" }, { "channel", idOf (c) }, { "notes", n } }));
                                 return a;
                             }, {} });
    L.steps.push_back (std::move (s));
}
void melody (Lesson& L, const Recipe& r)
{
    const auto cat = categoryOf (r.melody);
    LessonStep s { "Write the melody", String (r.melodySay) + " Keep it short: something you can hum works best.", {} };
    s.parts.push_back (choose ("Choose an instrument. Try **" + cat + "** in the browser (Pads, Keys, Plucks and Leads work too), and drag it onto the channel rack.", melodic(), r.melody, cat));
    s.parts.push_back ({ "**Double-click its name** in the channel rack to open it in the piano roll (or click it once and press F7).",
                         [] (const juce::var& S) { const auto c = channelFor (S, melodic()); return js::truthy (c) ? "rack-name:" + idOf (c) : String ("rack-pattern"); },
                         [] (const juce::var& S, const LessonUi& u) { return u.open.count ("roll") > 0 && isOne (model::chan (S, js::get (S, "sel")), melodic()); },
                         [] (const juce::var& S)
                         {
                             Actions a;
                             if (const auto c = channelFor (S, melodic()); js::truthy (c))
                                 a.add (obj ({ { "do", "select" }, { "channel", idOf (c) } }));
                             a.add (obj ({ { "do", "open" }, { "window", "roll" } }));
                             return a;
                         }, {} });
    LessonPart p;
    p.text = "Click in the grid to add notes; drag a note's right edge to make it longer. A chord is three notes at once: take a lit row, skip one, take the next, skip one, take the next. "
             "The outlines show an example, but make up your own.";
    p.target = [r] (const juce::var& S) { return rollTarget (S, melodic(), chordNotes (S, r)); };
    p.done = [] (const juce::var& S, const LessonUi&) { return hits (S, model::curPat (S), melodic()) >= 4; };
    p.example = [r] (const juce::var& S)
    {
        const auto c = channelFor (S, melodic());
        return one (obj ({ { "do", "notes" }, { "channel", js::truthy (c) ? idOf (c) : model::findSound (r.melody) }, { "replace", true }, { "notes", chordNotes (S, r) } }));
    };
    s.parts.push_back (std::move (p));
    s.parts.push_back (press ("Press **Space** and listen. Drag notes up or down until you like it."));
    L.steps.push_back (std::move (s));
}
void bass (Lesson& L, const Recipe& r)
{
    const auto cat = categoryOf (r.bass);
    const bool is808 = cat == "808s";
    LessonStep s { is808 ? "Add the 808" : "Add the bass", r.bassSay, {} };
    s.parts.push_back (choose ("Choose one from **" + cat + "**" + (cat == "Bass" ? " (or 808s)" : cat == "808s" ? " (or Bass)" : ", for example the **Log Drum**,") + " and drag it onto the channel rack, or click this line to keep the one you have.", lows(), r.bass, cat));
    s.parts.push_back ({ "**Double-click its name** to open it in the piano roll.",
                         [] (const juce::var& S) { const auto c = channelFor (S, lows()); return js::truthy (c) ? "rack-name:" + idOf (c) : String ("rack-pattern"); },
                         [] (const juce::var& S, const LessonUi& u) { return u.open.count ("roll") > 0 && isOne (model::chan (S, js::get (S, "sel")), lows()); },
                         [] (const juce::var& S)
                         {
                             Actions a;
                             if (const auto c = channelFor (S, lows()); js::truthy (c))
                                 a.add (obj ({ { "do", "select" }, { "channel", idOf (c) } }));
                             a.add (obj ({ { "do", "open" }, { "window", "roll" } }));
                             return a;
                         }, {} });
    LessonPart p;
    p.text = String ("Place low notes, around C1 to G2. The safe choice is the **lowest note of each chord**. Too low to hear which note it is? Write it higher first, then press Ctrl+A and Shift+Down to drop it an octave.")
           + (is808 ? " Keep the notes from overlapping: two 808s at once turn to mud." : "");
    p.target = [r] (const juce::var& S) { return rollTarget (S, lows(), bassNotes (S, r)); };
    p.done = [] (const juce::var& S, const LessonUi&) { return hits (S, model::curPat (S), lows()) >= 2; };
    p.example = [r] (const juce::var& S)
    {
        const auto c = channelFor (S, lows());
        return one (obj ({ { "do", "notes" }, { "channel", js::truthy (c) ? idOf (c) : model::findSound (r.bass) }, { "replace", true }, { "notes", bassNotes (S, r) } }));
    };
    s.parts.push_back (std::move (p));
    if (String (r.id) == "drill")
        s.parts.push_back ({ "Make it slide: press **Glide** and pick 100 ms, then let two notes touch.", at ("roll-glide"),
                             [] (const juce::var& S, const LessonUi&) { const auto c = channelFor (S, lows()); return js::truthy (c) && js::toNumber (js::get (c, "glide")) > 0; },
                             [] (const juce::var& S) { return one (obj ({ { "do", "mix" }, { "channel", idOf (channelFor (S, lows())) }, { "glide", 100 } })); }, {} });
    L.steps.push_back (std::move (s));
}
void fuller (Lesson& L, const Recipe& r)
{
    const auto cat = categoryOf (r.layer);
    LessonStep s { "Make it fuller", "One instrument sounds thin. Producers let a second one play the same notes, quieter, often an octave up.", {} };
    s.parts.push_back ({ "**Right-click** your melody's name and choose **Layer with another sound**. Something from **" + cat + "** would suit it.",
                         [] (const juce::var& S) { const auto c = channelFor (S, melodic()); return js::truthy (c) ? "rack-name:" + idOf (c) : String ("rack-pattern"); },
                         [] (const juce::var& S, const LessonUi&)
                         {
                             int n = 0;
                             if (auto* cs = js::get (S, "channels").getArray())
                                 for (auto& c : *cs)
                                     n += isOne (c, melodic()) && hits (model::curPat (S), c) > 0 ? 1 : 0;
                             return n >= 2;
                         },
                         [r] (const juce::var& S)
                         {
                             const auto c = channelFor (S, melodic());
                             return one (obj ({ { "do", "layer" }, { "channel", js::truthy (c) ? idOf (c) : String ("lead") }, { "sound", model::findSound (r.layer) }, { "octave", 1 } }));
                         }, {} });
    s.parts.push_back (press ("Listen to them together. Turn the new one down with its volume knob until you only just notice it."));
    L.steps.push_back (std::move (s));
}
void mix (Lesson& L, const Recipe& r)
{
    const auto melodicStrip = [] (const juce::var& S) { const auto c = channelFor (S, melodic()); return js::truthy (c) ? idOf (c) : String(); };
    LessonStep s { "Clean up the mix", "The low notes belong to the kick and the bass. Take them out of everything else and the beat gets clearer and louder at once.", {} };
    s.parts.push_back ({ "Open the **mixer** with this button (or F9). Every sound has a strip with a volume fader.", at ("btn-mix"), [] (const juce::var&, const LessonUi& u) { return u.open.count ("mix") > 0; },
                         [] (const juce::var&) { return one (obj ({ { "do", "open" }, { "window", "mix" } })); }, {} });
    s.parts.push_back ({ "Click your **melody's strip**, then turn its **Low** knob below 0.", [melodicStrip] (const juce::var& S) { return "mix-low:" + melodicStrip (S); },
                         [] (const juce::var& S, const LessonUi&)
                         {
                             if (auto* cs = js::get (S, "channels").getArray())
                                 for (auto& c : *cs)
                                     if (isOne (c, melodic()) && js::toNumber (js::get (c, "eq")[0]) <= -1)
                                         return true;
                             return false;
                         },
                         [melodicStrip] (const juce::var& S) { return one (obj ({ { "do", "mix" }, { "channel", melodicStrip (S) }, { "eq", obj ({ { "low", -8 } }) } })); }, {} });
    if (r.sidechain)
        s.parts.push_back ({ "Open the **Sidechain** window with its button up top, then press **On**. Everything ducks for a moment when the kick hits. That is the pumping you know from the genre.",
                             at ("sc-on"), [] (const juce::var& S, const LessonUi&) { return js::truthy (js::get (js::get (S, "asc"), "on")); },
                             [] (const juce::var&) { return one (obj ({ { "do", "autoSidechain" }, { "on", true } })); }, {} });
    s.parts.push_back ({ "Click the **Master** strip and set its clipper to **Soft**. It rounds off the loudest peaks, so the beat can be loud without crackling.", at ("mix-clip"),
                         [] (const juce::var& S, const LessonUi&) { const auto m = js::get (js::get (S, "clip"), "mode").toString(); return m == "soft" || m == "hard"; },
                         [] (const juce::var&) { return one (obj ({ { "do", "master" }, { "clip", "soft" }, { "clipDrive", .3 } })); }, {} });
    L.steps.push_back (std::move (s));
}
void arrange (Lesson& L, const Recipe& r)
{
    LessonStep s { "Make a version without drums", "A song needs change. The easiest way: the same music with something taken out.", {} };
    s.parts.push_back ({ "Press **Clone** at the top of the channel rack. You now have a copy of your pattern, and it is the one you see.", at ("rack-clone"),
                         [] (const juce::var& S, const LessonUi&)
                         {
                             int n = 0;
                             if (auto* ps = js::get (S, "patterns").getArray())
                                 for (auto& p : *ps)
                                     n += content (S, p) > 0 ? 1 : 0;
                             return n >= 2;
                         },
                         [] (const juce::var& S) { return one (obj ({ { "do", "copyPattern" }, { "pattern", js::get (fullPattern (S), "id") }, { "name", "Intro" } })); }, {} });
    s.parts.push_back ({ "In the copy, take the drums out: **Ctrl-click** the drums' names to pick them all, right-click one and choose **Clear them in this pattern**. Your first pattern keeps its drums.",
                         [] (const juce::var& S) { const auto c = channelFor (S, drumCats()); return js::truthy (c) ? "rack-name:" + idOf (c) : String ("rack-pattern"); },
                         [] (const juce::var& S, const LessonUi&) { return js::truthy (quietPattern (S)); },
                         [] (const juce::var& S)
                         {
                             Actions a;
                             if (auto* cs = js::get (S, "channels").getArray())
                                 for (auto& c : *cs)
                                     if (isOne (c, drumCats()) && hits (model::curPat (S), c) > 0)
                                         a.add (obj ({ { "do", "clear" }, { "channel", idOf (c) } }));
                             return a;
                         }, {} });
    L.steps.push_back (std::move (s));

    LessonStep t { "Build the song", r.arrange, {} };
    t.parts.push_back ({ "Open the **playlist** with this button (or F5). Time runs from left to right, one box is one bar.", at ("btn-list"), [] (const juce::var&, const LessonUi& u) { return u.open.count ("list") > 0; },
                         [] (const juce::var&) { return one (obj ({ { "do", "open" }, { "window", "list" } })); }, {} });
    t.parts.push_back ({ "Pick the version **without drums** here, then click in the grid at bar 1 and again right after it, for a 4-bar intro.", at ("list-pattern"),
                         [] (const juce::var& S, const LessonUi&)
                         {
                             const auto cl = clipsOf (S);
                             return std::any_of (cl.begin(), cl.end(), [&S] (auto& k) { const auto p = model::pat (S, js::get (k, "p")); return content (S, p) > 0 && hits (S, p, drumCats()) == 0; });
                         },
                         [] (const juce::var& S) { return one (obj ({ { "do", "place" }, { "pattern", js::get (quietPattern (S), "id") }, { "track", 1 }, { "bar", 1 }, { "repeat", 2 } })); }, {} });
    t.parts.push_back ({ "Now pick your **full pattern** and click it in after the intro, for at least 4 bars. Drag a clip to move it, right-click removes it.", at ("list-pattern"),
                         [] (const juce::var& S, const LessonUi&)
                         {
                             const auto cl = clipsOf (S);
                             double end = 0;
                             bool full = false;
                             for (auto& k : cl)
                             {
                                 end = std::max (end, js::toNumber (js::get (k, "s")) + model::clipLen (S, k));
                                 full = full || hits (S, model::pat (S, js::get (k, "p")), drumCats()) > 0;
                             }
                             return full && end >= 8 * 16;
                         },
                         [] (const juce::var& S) { return one (obj ({ { "do", "place" }, { "pattern", js::get (fullPattern (S), "id") }, { "track", 1 }, { "bar", 5 }, { "repeat", 4 } })); }, {} });
    t.parts.push_back ({ "Switch from Pattern to **Song** here (or press L). Pattern plays only the pattern you are editing, Song plays the playlist.", at ("mode"),
                         [] (const juce::var& S, const LessonUi&) { return js::get (S, "mode").toString() == "song"; }, [] (const juce::var&) { return one (obj ({ { "do", "mode" }, { "value", "song" } })); }, {} });
    t.parts.push_back (press ("Press **Space** and listen to your song from the start."));
    L.steps.push_back (std::move (t));
}
void finish (Lesson& L, const Recipe& r)
{
    LessonStep s { "You made a " + String (r.title).toLowerCase().replace ("r&b", "R&B").replace ("uk garage", "UK garage") + " beat", "Keep going if you like: a second melody for the middle, another drum sound, a fade at the end. When you are happy with it, save it and export it.", {} };
    s.parts.push_back ({ "Save it: **Project**, then **Save** (or Ctrl+S).", at ("project"), {}, {}, {} });
    s.parts.push_back ({ "**Export** makes an MP3 or WAV you can send to people.", at ("export"), {}, {}, {} });
    L.steps.push_back (std::move (s));
}
} // namespace

const std::vector<LessonGenre>& lessonGenres()
{
    static const std::vector<LessonGenre> g = []
    {
        std::vector<LessonGenre> out;
        for (auto& r : recipes())
            out.push_back ({ r.id, r.title });
        return out;
    }();
    return g;
}

String lessonGenreIn (const String& text)
{
    const std::wstring w (text.toLowerCase().toWideCharPointer());
    // the more particular names first ("hyperpop" before "pop", "dubstep" before "dub")
    static const std::vector<std::pair<const Recipe*, std::wregex>> all = []
    {
        std::vector<std::pair<const Recipe*, std::wregex>> out;
        for (auto& r : recipes())
            out.emplace_back (&r, std::wregex (r.re, std::regex::ECMAScript));
        std::stable_sort (out.begin(), out.end(), [] (auto& a, auto& b)
        {
            const auto broad = [] (const Recipe* r) { const String id (r->id); return id == "house" || id == "pop" || id == "boombap" || id == "trap" ? 1 : 0; };
            return broad (a.first) < broad (b.first);
        });
        return out;
    }();
    for (auto& [r, re] : all)
        if (std::regex_search (w, re))
            return r->id;
    return {};
}

Lesson makeLesson (const String& id)
{
    const auto& r = recipeOf (id);
    Lesson L;
    L.genre = r.id;
    L.title = r.title;
    ready (L, r);
    tempo (L, r);
    key (L, r);
    if (r.melodyFirst)
    {
        melody (L, r);
        drums (L, r);
        feelStep (L, r);
        bass (L, r);
    }
    else
    {
        drums (L, r);
        feelStep (L, r);
        bass (L, r);
        melody (L, r);
    }
    fuller (L, r);
    mix (L, r);
    arrange (L, r);
    finish (L, r);
    return L;
}

void LessonProgress::begin (const LessonStep& step, const juce::var& S)
{
    ticked.assign (step.parts.size(), false);
    before.clear();
    for (auto& p : step.parts)
        before.push_back (p.choice ? p.choice (S) : String());
}

void LessonProgress::update (const LessonStep& step, const juce::var& S, const LessonUi& ui)
{
    if (ticked.size() != step.parts.size())
        begin (step, S);
    for (size_t i = 0; i < step.parts.size(); ++i)
    {
        const auto& p = step.parts[i];
        if (ticked[i])
            continue;
        bool now = p.done && p.done (S, ui);
        if (p.choice)
        {
            const auto c = p.choice (S);
            now = now || (c.isNotEmpty() && c != before[i]);
        }
        // in order: pressing play early doesn't tick "listen to it" before there is something to hear
        bool earlier = true;
        for (size_t k = 0; k < i; ++k)
            earlier = earlier && (ticked[k] || step.parts[k].choice != nullptr);
        if (now && earlier)
        {
            ticked[i] = true;
            for (size_t k = 0; k < i; ++k) // (a sound that was there already, and is used now, was chosen)
                ticked[k] = true;
        }
    }
}

int LessonProgress::current() const
{
    for (size_t i = 0; i < ticked.size(); ++i)
        if (! ticked[i])
            return static_cast<int> (i);
    return -1;
}
} // namespace bb::assistant
