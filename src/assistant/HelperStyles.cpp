#include "assistant/HelperStyles.h"

#include "assistant/MusicMap.h"

#include "model/Lookup.h"
#include "model/SoundCatalog.h"

#include <map>
#include <optional>
#include <regex>

namespace bb::assistant
{
using juce::String;
using juce::StringArray;

namespace
{
// one line of a table; "|" parts entries, "," parts choices, ";" parts whole alternatives
struct Row
{
    const char *id, *name, *genre;
    double lo, hi, swing;
    const char *scale, *grooves, *sounds, *chords, *feel, *mix, *why;
    const wchar_t* re = nullptr; // an artist's name; empty: the id
};

Style styleOf (const Row& w)
{
    Style s;
    s.id = w.id;
    s.name = String::fromUTF8 (w.name);
    s.genre = w.genre;
    s.lo = w.lo;
    s.hi = w.hi;
    s.swing = w.swing;
    s.scale = w.scale;
    s.feel = w.feel;
    s.mix = w.mix;
    s.why = String::fromUTF8 (w.why);
    const auto entries = [] (const String& text, const auto& each)
    {
        for (auto& e : StringArray::fromTokens (text, "|", ""))
            if (e.trim().isNotEmpty())
                each (e.trim().upToFirstOccurrenceOf (" ", false, false), e.trim().fromFirstOccurrenceOf (" ", false, false).trim());
    };
    for (auto& g : StringArray::fromTokens (w.grooves, ";", ""))
    {
        Style::Parts p;
        entries (g, [&p] (const String& role, const String& steps) { p.emplace_back (role, steps); });
        if (! p.empty())
            s.grooves.push_back (p);
    }
    entries (w.sounds, [&s] (const String& role, const String& ids)
    {
        auto list = StringArray::fromTokens (ids, ",", "");
        list.trim();
        s.sounds.emplace_back (role, list);
    });
    for (auto& c : StringArray::fromTokens (w.chords, ";", ""))
    {
        std::vector<int> d;
        for (auto& n : StringArray::fromTokens (c.trim(), " ", ""))
            d.push_back (n.getIntValue());
        if (! d.empty() && c.trim().isNotEmpty())
            s.chords.push_back (d);
    }
    return s;
}

const std::vector<Row>& genreRows()
{
    static const std::vector<Row> rows {
        { "house", "House", "", 0, 0, -1, "minor",
          "kick x---x---x---x---|clap ----x-------x---|openhat --x---x---x---x-|hat x-x-x-x-x-x-x-x-|bass --x---x---x--xx-; kick x---x---x---x---|clap ----x-------x---|openhat --x---x---x---x-|shaker x-xxx-xxx-xxx-xx|bass x--x--x---x--x--; kick x---x---x---x--x|clap ----x-------x---|hat --x---x---x---xx|rim ---x--x----x--x-|bass --xx--x---xx--x-",
          "kick punchy-kick,deep-house-kick,garage-kick,bouncy-kick,click-kick|clap house-clap,short-house-clap,tight-clap,machine-clap,crowd-clap|openhat house-open-hat,classic-open-hat,disco-open-hat,sizzle-open-hat|hat house-hat,crisp-hat,analog-hat,shuffle-hat|shaker fast-shaker,real-shaker,cabasa|rim side-stick,woody-rim,real-claves|bass pluck-bass,organ-bass,garage-bass,donk-bass,rubber-bass,fat-mono-bass|chords house-organ-chord,real-grand,bright-piano,drawbar-organ,detroit-chord,electric-grand|lead synth-pluck,vox-chop,future-pluck,real-vibes,square-pluck",
          "0 5 2 6; 0 3; 0 5 3 4; 0 6 5 6", "offbeat", "chords reverb .15|lead delay .2 reverb .2",
          "a kick on every beat, open hats between the beats and short chords off the beat" },
        { "techno", "Techno", "", 0, 0, -1, "minor",
          "kick x---x---x---x---|openhat --x---x---x---x-|rim ---x---x---x--x-|bass -xxx-xxx-xxx-xxx; kick x---x---x---x---|hat --x---x---x---x-|clap ----x-------x---|shaker xxxxxxxxxxxxxxxx|bass --x---x---x---x-; kick x---x---x---x---|ride --x---x---x---x-|hat x-xxx-xxx-xxx-xx|tom ------x--x----x-|bass -xx--xx--xx--xx-",
          "kick techno-kick,long-techno-kick,rumble-kick,hard-kick,psy-kick|openhat dark-open-hat,noise-open-hat,house-open-hat|hat analog-hat,tight-noise-hat,dark-hat,ringy-hat|rim machine-rim,click,square-rim,metal-hit|clap machine-clap,dirty-clap,reverb-clap|shaker cabasa,fast-shaker|ride machine-ride,ride|tom machine-tom-low,synth-tom|bass techno-bass,acid-bass,rolling-bass,sine-bass,electro-bass|chords dub-chord,dark-pad,rave-stab,minor-7-pad-chord|lead acid-lead,blip-lead,pulse-lead,stab-pluck,fm-lead",
          "0 0; 0 1; 0 6", "sparse", "chords reverb .35 delay .25|lead delay .3",
          "a hard kick, a low rumble on one note and small changes over a long time" },
        { "trance", "Trance", "", 0, 0, -1, "minor",
          "kick x---x---x---x---|clap ----x-------x---|openhat --x---x---x---x-|hat xxxxxxxxxxxxxxxx|bass --xx--xx--xx--xx; kick x---x---x---x---|clap ----x-------x---|openhat --x---x---x---x-|bass -xxx-xxx-xxx-xxx",
          "kick punchy-kick,big-room-kick,psy-kick,click-kick|clap reverb-clap,big-clap|openhat long-open-hat,classic-open-hat|hat bright-hat,crisp-hat|bass rolling-bass,saw-bass,square-bass|chords supersaw-pad,trance-pad,sweep-pad|lead trance-lead,supersaw-lead,arp-pluck,sync-lead",
          "0 5 2 6; 0 5 3 4; 5 6 0 0", "pulse rolling", "lead reverb .35 delay .3 width .4|chords width .4 reverb .25",
          "a rolling bass between the kicks, wide supersaws and a melody that climbs" },
        { "drum and bass", "Drum and bass", "", 0, 0, -1, "minor",
          "kick x---------x-----|snare ----x-------x---|hat x-x-x-x-x-x-x-x-|shaker -x-x-x-x-x-x-x-x|bass x---------x-----; kick x-x-------x-----|snare ----x--x-x--x---|hat x-x-x-x-x-x-x-x-|ride x---x---x---x---|bass x--x------x--x--; kick x-----x---x-----|snare ----x-------x--x|hat xxx-xxx-xxx-xxx-|bass x-------x-x-----",
          "kick punchy-kick,short-punchy-kick,tight-crisp-hat|snare jungle-snare,break-snare,tight-snare,piccolo-snare,real-snaretight|hat tight-crisp-hat,acoustic-hat,shuffle-hat,real-hat|shaker egg-shaker,fast-shaker|ride ride,real-ride|bass reese-bass,neuro-bass,pure-sub,growl-bass,wobble-bass|chords airy-pad,sweep-pad,ambient-pad,mellow-ep|lead glass-pluck,dreamy-lead,vox-chop,water-pluck",
          "0 5; 0 5 2 6; 0 3 5 4", "simple sparse", "chords reverb .4 width .3|lead reverb .35 delay .25",
          "fast broken drums, a big snare and long, deep bass notes under them" },
        { "trap", "Trap", "", 0, 0, -1, "minor",
          "kick x------x-x------|clap --------x-------|hat x-x-x-x-x-xxx-x-|openhat -------------x--|bass x------x-x------; kick x-----x---x--x--|snare --------x-------|hat x-x-xxx-x-x-x-xx|rim ---x--------x---|bass x-----x---x--x--; kick x--x------x-----|clap --------x-------|hat xxx-x-x-xx-xx-x-|openhat ------x---------|bass x--x------x-----; kick x---------x---x-|snare --------x------x|hat x-xxx-x-x-xxxx-x|bass x---------x---x-",
          "kick trap-kick,hard-trap-kick,dirty-trap-kick,short-punchy-kick,boom-kick|clap trap-clap,short-trap-clap,snap-clap,dirty-trap-clap|snare trap-snare,short-trap-snare,snap-snare,dirty-trap-snare|hat trap-hat,dirty-trap-hat,tick-hat,crisp-hat|openhat trap-open-hat,noise-open-hat,dark-open-hat|rim trap-rim,tick-rim,finger-snap|bass classic-808,trap-808,punchy-808,distorted-808,long-808,boom-808|chords dark-pad,string-pad,dark-choir,felt-piano,slow-strings|lead bell-pluck,fm-bell,tiny-bell,music-box,real-nylon,bell-lead,real-realflute,dark-ep",
          "0 5; 0 0 5 4; 0 5 3 4; 0 6 5 6", "sparse follow", "lead reverb .3 delay .2|chords reverb .3 tone .4",
          "an 808 that follows the kick, a clap on the third beat, rolling hats and a dark, simple melody" },
        { "drill", "Drill", "", 0, 0, -1, "minor",
          "kick x-----x---x-----|snare ------x-----x---|hat x--x--x-x--x--x-|openhat --------------x-|bass x-----x---x--x--; kick x--x------x---x-|snare ------x-------x-|hat x--x--x--x--x-xx|rim ---x-------x----|bass x--x------x---x-; kick x---------x--x--|clap ------x-----x---|hat x--xx-x-x--xx-x-|bass x---x-----x--x--",
          "kick trap-kick,short-boom-kick,hard-trap-kick,short-punchy-kick|snare trap-snare,rim-snare,snap-snare,tight-snare|clap trap-clap,snap-clap|hat trap-hat,tick-hat,tight-crisp-hat|openhat trap-open-hat,dark-open-hat|rim trap-rim,rimshot|bass drill-808,dirty-drill-808,smooth-808,long-808|chords dark-pad,slow-strings,dark-choir,felt-piano,real-violins|lead felt-piano,real-vspic,real-violin,bell-pluck,vox-ah,real-nylon",
          "0 5; 0 5 4 4; 0 3 5 4; 0 1", "sparse follow glide", "lead reverb .35|chords reverb .35 tone .35",
          "808s that slide between notes, hats in groups of three and a snare that lands late" },
        { "phonk", "Phonk", "", 0, 0, -1, "minor",
          "kick x--x--x---x-x---|clap ----x-------x---|cowbell x-xx-x-xx-x-xx-x|hat x-x-x-x-x-x-x-x-|bass x--x--x---x-x---; kick x---x---x---x---|clap ----x-------x---|openhat --x---x---x---x-|cowbell x--x--x-x--x--xx|bass x---x---x---x---",
          "kick blown-kick,hard-kick,dirty-machine-kick,dirty-boom-kick|clap dirty-clap,lo-fi-machine-clap,dirty-trap-clap|snare dirty-machine-snare|cowbell phonk-cowbell,cowbell|hat dirty-hat,lo-fi-hat,dirty-crisp-hat|openhat dirty-classic-open-hat|bass phonk-808,fuzz-808,distorted-808,dirty-punchy-808|chords dark-choir,tape-pad,dark-pad|lead phonk-cowbell,buzz-pluck,hard-lead",
          "0 0; 0 1; 0 5", "busy follow", "lead drive .3|bass drive .3",
          "a distorted 808, a cowbell playing the melody and everything a little too loud" },
        { "hip hop", "Hip hop", "", 0, 0, -1, "minor",
          "kick x-------x-x-----|snare ----x-------x---|hat x-x-x-x-x-x-x-x-|bass x-----x-x-------; kick x--x------x-----|snare ----x-------x--x|hat x-x-x-x-x-x-x-xx|bass x--x------x-----; kick x-x-----x--x----|snare ----x-------x---|hat x-x-xxx-x-x-x-x-|openhat ------x---------|bass x-x-----x--x----",
          "kick boom-bap-kick,dirty-boom-bap-kick,lo-fi-boom-bap-kick,real-kicklofi|snare boom-bap-snare,short-boom-bap-snare,real-snarelofi,break-snare,fat-snare|hat lo-fi-hat,real-hatlofi,acoustic-hat,pedal-hat|openhat lo-fi-open-hat,real-hathalf|bass real-fbass,upright-bass,finger-bass,mellow-bass|chords real-rhodes,mellow-ep,lo-fi-keys,jazz-organ,real-knight|lead real-mute,real-vibes,real-jazzg,real-sax,real-trumpet,brass-stab",
          "0 3; 0 5 3 4; 1 4 0 5; 0 6 5 4", "sevenths sparse", "chords tone .42|lead reverb .15",
          "dusty drums that swing, a round bass and a jazzy loop" },
        { "lofi", "Lo-fi", "", 0, 0, -1, "",
          "kick x------x--x-----|snare ----x-------x---|hat x-x-x-x-x-x-x-xx|shaker --x---x---x---x-|bass x-------x-------; kick x---------x--x--|rim ----x-------x---|hat x-x-x-x-x-x-x-x-|bass x---------x-----; kick x-----xx--x-----|snare ----x-------x---|hat --x---x---x---x-|bass x-----x---------",
          "kick lo-fi-kick,soft-kick,real-kicklofi,lo-fi-deep-house-kick|snare lo-fi-snare,brush-snare,real-snarelofi,lo-fi-tight-snare|rim lo-fi-rim,real-cross,side-stick|hat lo-fi-hat,soft-hat,real-hatlofi|shaker soft-shaker,egg-shaker|bass mellow-bass,real-fbass,sine-bass,upright-bass|chords real-rhodes,lo-fi-keys,mellow-ep,felt-piano,lo-fi-chord|lead lo-fi-pluck,real-jazzg,real-realflute,kalimba,soft-sine-lead,real-nylon,vibraphone",
          "1 4 0 5; 0 5 1 4; 3 4 2 5; 0 3", "sevenths sparse", "chords tone .38 reverb .15|lead tone .42 reverb .3",
          "slow, soft drums, warm four-note chords and the highs rolled off, like an old tape" },
        { "R&B", "R&B", "", 0, 0, -1, "minor",
          "kick x------x--x-----|snare ----x-------x---|hat x-x-x-xxx-x-x-x-|bass x-----x---x-----; kick x--x------x---x-|rim ----x-------x---|hat x-xxx-x-x-xxx-x-|bass x--x------x-----; kick x-------x------x|clap ----x-------x---|hat x-x-x-x-x-xxx-x-|bass x-------x------x",
          "kick soft-kick,sub-kick,short-boom-kick|snare snap-snare,clap-snare,tight-snare|clap snap-clap,soft-clap|rim finger-snap,roomy-snap,real-snap|hat soft-hat,crisp-hat,tight-analog-hat|bass smooth-808,sub-808,mellow-bass,finger-bass|chords real-rhodes,chorus-ep,mellow-ep,warm-pad,electric-grand|lead real-clean,soft-pluck,dreamy-lead,vox-oo,real-nylon",
          "3 2 1 4; 5 4 3 0; 0 3 5 4; 3 4 2 5", "sevenths sparse", "chords reverb .25 width .2|lead reverb .35 delay .2",
          "slow drums, rich four-note chords and plenty of empty space for a voice" },
        { "reggaeton", "Reggaeton", "", 0, 0, -1, "minor",
          "kick x---x---x---x---|snare ---x--x----x--x-|hat x-x-x-x-x-x-x-x-|bass x-----x-x-----x-; kick x---x---x---x---|snare ---x--x----x--x-|rim x--x--x-x--x--x-|bass x--x--x-x--x--x-",
          "kick punchy-kick,deep-house-kick,short-boom-kick|snare dembow-snare,rim-snare,piccolo-snare|hat crisp-hat,shuffle-hat|rim timbale,woody-rim|bass smooth-808,warm-808,sub-pluck,rubber-bass|chords real-nylon,synth-pluck,minor-7-pad-chord,airy-pad|lead real-nylon,marimba,future-pluck,vox-chop,pan-flute,steel-pan",
          "0 5 2 6; 5 6 0 0; 0 3 5 4", "offbeat", "lead reverb .25 delay .2",
          "the dembow rhythm, where the snare answers the kick, under a simple minor melody" },
        { "afro", "Afrobeats", "", 0, 0, -1, "major",
          "kick x--x----x--x----|rim ---x--x---x--x--|shaker x-xxx-xxx-xxx-xx|bass x--x--x---x-----; kick x-----x-x---x---|clap ------x-------x-|shaker x-x-x-x-x-x-x-x-|cowbell x--x---x--x-x---|bass x-----x-x-----x-",
          "kick afro-kick,soft-kick,deep-house-kick|rim woody-rim,real-claves,side-stick|clap soft-clap,real-claps|shaker shekere,real-shaker,soft-shaker|cowbell agogo-high,real-cowbell|snare rim-snare|hat soft-hat|bass smooth-808,real-fbass,log-drum,rubber-bass|chords real-nylon,mellow-ep,real-rhodes,warm-pad|lead real-mbira,real-clean,marimba,real-balafon,flute,real-sax",
          "0 3 4 3; 3 4 5 0; 0 5 3 4", "offbeat sevenths", "lead reverb .2 delay .15",
          "a relaxed off-beat kick, shakers and wood percussion, and bright, short melodies" },
        { "amapiano", "Amapiano", "", 0, 0, -1, "minor",
          "kick x---x---x---x---|shaker xxxxxxxxxxxxxxxx|rim --x--x----x--x--|clap ----x-------x---|bass ---x--x--x-x--x-; kick x---------x-----|shaker x-xxx-xxx-xxx-xx|rim ---x--x----x--x-|bass --x--x-x---x-xx-",
          "kick deep-house-kick,soft-kick,afro-kick|shaker shekere,cabasa,real-shaker|rim woody-rim,side-stick,knock|clap soft-clap,snap-clap|bass log-drum,deep-log-drum,woody-log-drum|chords mellow-ep,real-rhodes,jazz-organ,warm-pad|lead real-realflute,vox-chop,real-sax,future-pluck",
          "1 4 0 5; 0 3; 5 3 0 4", "sevenths offbeat", "chords reverb .3|lead reverb .35 delay .2",
          "a log drum playing the bass line, constant shakers and jazzy chords" },
        { "jersey club", "Jersey club", "", 0, 0, -1, "minor",
          "kick x---x---x--x--x-|clap ----x-------x---|hat --x---x---x---x-|bass x---x---x--x--x-; kick x---x---x--x--x-|snare ----x-----x-x---|openhat --x---x---x---x-|bass x-------x--x--x-",
          "kick short-punchy-kick,hard-trap-kick,garage-kick|clap tight-clap,trap-clap,snap-clap|snare snap-snare,tight-snare|hat crisp-hat,trap-hat|openhat trap-open-hat,classic-open-hat|bass bouncy-808,short-808,tight-808|chords future-chord,airy-pad,bright-ep|lead vox-chop,vox-pluck,future-pluck,square-pluck",
          "3 4 5 0; 5 3 0 4; 0 5", "offbeat", "lead reverb .25",
          "five kicks a bar with a triplet stumble at the end, and chopped voices" },
        { "UK garage", "UK garage", "", 0, 0, -1, "minor",
          "kick x---------x-----|clap ----x-------x---|hat --x---x---x---x-|rim ---x--x----x--x-|bass x-----x---x--x--; kick x------x--x-----|snare ----x-------x---|hat --x--xx---x--xx-|openhat ------x-------x-|bass --x--x----x--x-x",
          "kick garage-kick,short-punchy-kick,bouncy-kick|clap tight-clap,house-clap|snare garage-snare,rim-snare|hat shuffle-hat,crisp-hat,house-hat|rim woody-rim,rimshot,knock|openhat house-open-hat,short-classic-open-hat|bass garage-bass,organ-bass,reese-bass,sub-pluck|chords organ-pad,bright-ep,house-organ-chord,mellow-ep|lead vox-chop,vox-eh,square-pluck,organ-lead",
          "0 5 3 4; 0 3; 5 4 3 4", "offbeat sevenths", "lead reverb .25 delay .25",
          "skipping, swung drums with gaps in the kick, a warm bass and chopped vocals" },
        { "dubstep", "Dubstep", "", 0, 0, -1, "minor",
          "kick x-----x---x-----|snare --------x-------|hat x-x-x-xxx-x-x-x-|bass x--x--x---xx-x--; kick x---------x--x--|snare --------x-------|hat --x-x-x---x-x-x-|openhat ------x---------|bass x-xx--x---x-x---",
          "kick hard-kick,big-room-kick,hard-punchy-kick|snare dubstep-snare,fat-snare,gated-snare|hat noise-hat,dirty-hat|openhat noise-open-hat|bass wobble-bass,growl-bass,neuro-bass,slow-wobble-bass,distorted-bass|chords dark-pad,cinematic-pad,sweep-pad|lead screamer-lead,hard-lead,laser-lead,talk-lead,real-violin",
          "0 5; 0 0; 0 1", "sparse", "bass drive .3|lead reverb .25",
          "half-time drums with a huge snare on the third beat, and a bass that growls and wobbles" },
        { "disco", "Disco", "", 0, 0, -1, "minor",
          "kick x---x---x---x---|clap ----x-------x---|openhat --x---x---x---x-|hat xx-xxx-xxx-xxx-x|bass x-x-x-x-x-x-x-x-; kick x---x---x---x---|snare ----x-------x---|openhat --x---x---x---x-|tambourine --x---x---x---x-|bass x-x-xx-xx-x-xx-x",
          "kick real-kick,punchy-kick,acoustic-kick|clap real-claps,house-clap|snare real-snaretight,rock-snare|openhat disco-open-hat,real-hatopen|hat real-hat,acoustic-hat|tambourine real-tamb,tambourine|bass real-fbass,slap-bass,funk-bass,muted-pick-bass|chords strings-ensemble,real-clean,electric-grand,real-violins|lead brass-section,real-trumpet,real-violins,funk-clav",
          "0 3; 0 5 2 6; 5 1 2 0; 0 6 5 4", "octaves offbeat sevenths", "chords width .2 reverb .15",
          "a steady kick, open hats off the beat, an octave-jumping bass, strings and guitar chops" },
        { "funk", "Funk", "", 0, 0, -1, "dorian",
          "kick x--x------x--x--|snare ----x--5-5--x---|hat x-x-x-x-x-x-x-x-|bass x--x--xx--x-x---; kick x-x---x---x-----|snare ----x--5----x--5|hat xxxxxxxxxxxxxxxx|cowbell x---x---x---x---|bass x-x---x-xx--x-x-",
          "kick real-kick,acoustic-kick,short-acoustic-kick|snare real-snaretight,real-snare,rock-snare|hat real-hat,real-hatpedal,acoustic-hat|cowbell real-cowbell,cowbell|bass slap-bass,real-fbass,funk-bass,real-pbass|chords funk-clav,real-clean,jazz-organ,gospel-organ|lead brass-stab,real-tstab,real-sax,wah-lead,real-trumpet",
          "0 3; 0 0; 0 6 3 0", "offbeat sevenths busy", "bass drive .1",
          "everything lands hard on beat one, with quiet snare taps between and short guitar or clavinet chops" },
        { "rock", "Rock", "", 0, 0, -1, "minor",
          "kick x-------x-x-----|snare ----x-------x---|hat x-x-x-x-x-x-x-x-|crash x---------------|bass x-x-x-x-x-x-x-x-; kick x--x----x-------|snare ----x-------x---|openhat x---x---x---x---|bass x--x--x-x--x--x-; kick x-x-----x-x---x-|snare ----x-------x---|ride x-x-x-x-x-x-x-x-|bass x-x-----x-x---x-",
          "kick real-kick24,real-kick,acoustic-kick|snare real-snarefat,real-snarebig,rock-snare,real-snare|hat real-hat,acoustic-hat|openhat real-hatopen,real-hathalf|ride real-ride|crash real-crash|bass real-pbass,muted-pick-bass,real-fbass|chords real-driveg,crunch-guitar,power-chord|lead real-driveg,real-clean,rock-organ,crunch-guitar",
          "0 5 2 6; 0 6 5 6; 0 3 4 3; 0 2 3 5", "pulse", "chords drive .25 width .3|lead drive .2",
          "live drums, a picked bass on steady eighth notes and loud guitars" },
        { "metal", "Metal", "", 0, 0, -1, "phrygian",
          "kick x-x-x-xxx-x-x-xx|snare ----x-------x---|crash x-------x-------|bass x-x-x-xxx-x-x-xx; kick xxxxxxxxxxxxxxxx|snare ----x-------x---|ride x---x---x---x---|bass xxxxxxxxxxxxxxxx; kick x--x--x-x--x--x-|snare --------x-------|china x---x---x---x---|bass x--x--x-x--x--x-",
          "kick click-kick,real-kick24,short-acoustic-kick|snare real-snaretight,piccolo-snare,rock-snare|crash real-crash,china|ride real-ridebell|china real-china|hat real-hatopen|bass real-pbass,distorted-bass|chords real-driveg,power-chord,crunch-guitar|lead real-driveg,screamer-lead",
          "0 1; 0 5 6 0; 0 0 1 0", "busy pulse", "chords drive .5 width .4|bass drive .3|lead drive .3 delay .15",
          "double kick drums that lock with a low, muted guitar riff" },
        { "synthwave", "Synthwave", "", 0, 0, -1, "minor",
          "kick x---x---x---x---|snare ----x-------x---|hat xxxxxxxxxxxxxxxx|bass x-x-x-x-x-x-x-x-; kick x-----x-x-------|snare ----x-------x---|hat x-x-x-x-x-x-x-x-|tom -------------xxx|bass xxxxxxxxxxxxxxxx",
          "kick machine-kick,punchy-kick,dirty-machine-kick|snare gated-snare,machine-snare,noise-snare|hat analog-hat,tight-noise-hat|tom machine-tom-low,synth-tom|bass 80s-bass,saw-bass,electro-bass,square-bass|chords 80s-pad,poly-synth-keys,pulse-pad,warm-pad|lead saw-lead,brass-lead,square-lead,sync-lead,analog-pluck",
          "0 5 2 6; 5 6 0 0; 0 3 5 6", "rolling", "chords width .4 reverb .3|lead reverb .35 delay .3|snare reverb .35",
          "a pulsing synth bass, a big gated snare and warm 80s pads" },
        { "hyperpop", "Hyperpop", "", 0, 0, -1, "major",
          "kick x--x--x-x--x--x-|clap ----x-------x---|hat xxx-xxx-xxx-xxxx|bass x--x--x-x--x--x-; kick x---x---x---x---|snare ----x--x----x--x|hat x-xxx-xxx-xxx-xx|bass x-x-x-x-x-x-x-x-",
          "kick blown-kick,hard-kick,short-hardstyle-kick|clap tight-clap,dirty-clap|snare noise-snare,snap-snare,piccolo-snare|hat bright-hat,tight-noise-hat|bass distorted-808,fuzz-808,hoover-bass|chords supersaw-pad,poly-synth-keys,future-chord|lead hyper-lead,chip-lead,vox-pluck,bell-lead,chip-pluck",
          "3 4 5 0; 0 4 5 3; 3 0 4 5", "pulse busy", "bass drive .4|lead drive .15 width .3",
          "sugary melodies at double speed over a distorted 808" },
        { "pop", "Pop", "", 0, 0, -1, "major",
          "kick x-----x-x-------|clap ----x-------x---|hat x-x-x-x-x-x-x-x-|bass x-----x-x-----x-; kick x---x---x---x---|clap ----x-------x---|shaker x-x-x-x-x-x-x-x-|bass x-x-x-x-x-x-x-x-; kick x--x----x-------|snare ----x-------x---|hat x-x-x-x-x-x-x-xx|bass x--x----x--x----",
          "kick punchy-kick,short-punchy-kick,soft-kick|clap big-clap,snap-clap,real-claps|snare fat-snare,clap-snare|hat crisp-hat,soft-hat|shaker real-shaker,soft-shaker|bass fat-mono-bass,mellow-bass,finger-bass,sub-pluck|chords real-grand,bright-piano,poly-synth-keys,real-clean,warm-pad|lead future-pluck,soft-pluck,glockenspiel,real-nylon,whistle-lead,vox-oh",
          "0 4 5 3; 5 3 0 4; 0 5 3 4; 3 0 4 5", "pulse", "lead reverb .25 delay .15|chords width .2",
          "a clear, simple beat, four chords that repeat and a melody you remember" },
        { "jazz", "Jazz", "", 0, 0, -1, "dorian",
          "ride x---x-x-x---x-x-|hat ----x-------x---|kick 5-------5-------|bass x---x---x---x---; ride x---x-x-x---x-x-|snare ---------5----5-|hat ----x-------x---|bass x---x---x---x---",
          "ride real-ride,ride|hat real-hatpedal,pedal-hat|kick real-kick,soft-kick|snare brush-snare,real-snare|bass real-dbass,upright-bass|chords real-grand,real-rhodes,real-jazzg,jazz-organ|lead real-sax,real-mute,real-trumpet,real-vibes,real-clarinet",
          "1 4 0 0; 0 5 1 4; 2 5 1 4", "sevenths walking busy", "lead reverb .15",
          "a walking bass, swung ride cymbal and chords with sevenths" },
        { "bossa nova", "Bossa nova", "", 0, 0, -1, "major",
          "kick x--xx--xx--xx--x|rim x--x--x---x--x--|shaker x-x-x-x-x-x-x-x-|bass x--xx--xx--xx--x",
          "kick soft-kick,real-kick|rim real-cross,side-stick|shaker real-shaker,cabasa|bass real-dbass,real-fbass|chords real-nylon,nylon-guitar|lead real-realflute,real-sax,real-nylon",
          "0 1 4 0; 0 5 1 4", "sevenths offbeat sparse", "lead reverb .2",
          "a soft nylon guitar playing off the beat over a gentle clave" },
        { "cinematic", "Cinematic", "", 0, 0, -1, "minor",
          "tom x-------x--x----|crash x---------------|bass x---------------; tom x--x--x-x--x--x-|kick x-------x-------|bass x-------x-------; kick x---------------|bass x---------------",
          "tom taiko,real-timpani,timpani|crash real-swell,real-crash,gong|kick dub-kick,real-timpani,long-soft-kick|bass real-bbass,real-celli,pure-sub|chords real-violins,cinematic-pad,slow-strings,real-celli,synth-choir|lead real-horn,real-violin,felt-piano,real-celli,real-oboe",
          "0 5 2 6; 0 2 6 3; 0 5 3 4", "simple sparse", "chords reverb .5 width .4|lead reverb .5|tom reverb .4",
          "slow strings, big low drums and lots of room" },
        { "reggae", "Reggae", "", 0, 0, -1, "minor",
          "kick --------x-------|rim --------x-------|hat x-x-x-x-x-x-x-x-|bass x--x--x-----x-x-; kick x---x---x---x---|rim --------x-------|hat --x---x---x---x-|bass x--x----x--x----",
          "kick dub-kick,real-kick|rim real-cross,side-stick,rimshot|hat real-hat,acoustic-hat|snare rim-snare|bass dub-bass,real-fbass,mellow-bass|chords drawbar-organ,real-clean,dub-chord,reed-piano|lead real-mute,real-trombone,harmonium,organ-lead",
          "0 3; 0 6; 0 4 5 3", "offbeat", "chords delay .25 reverb .2|rim reverb .3 delay .2",
          "the drum hits on beat three, short organ or guitar chops off the beat, and a heavy bass" },
        { "country", "Country", "", 0, 0, -1, "major",
          "kick x-------x-------|snare ----x-------x---|hat x-x-x-x-x-x-x-x-|bass x-------x-------; kick x---x---x---x---|snare --x---x---x---x-|bass x---x---x---x---",
          "kick real-kick,acoustic-kick|snare real-snare,brush-snare|hat real-hat|bass real-fbass,upright-bass|chords steel-guitar,real-strumstick|lead real-banjo,steel-guitar,real-harmonica,real-violin",
          "0 3 4 0; 0 4 5 3; 3 0 4 0", "pulse", "lead reverb .15",
          "acoustic guitars, a simple two-beat rhythm and banjo or fiddle on top" },
    };
    return rows;
}

const std::vector<Row>& artistRows()
{
    static const std::vector<Row> rows {
        { "travis scott", "Travis Scott", "trap", 130, 155, -1, "minor", "",
          "chords dark-pad,vapor-pad,dark-choir,cinematic-pad|lead dreamy-lead,reed-wind,theremin,bell-pluck,warble-lead|bass distorted-808,boom-808,long-808",
          "0 5; 0 1; 0 6 5 0", "sparse follow", "lead reverb .5 delay .35|chords reverb .5 tone .3",
          "dark, washed-out synths in a huge room, a heavy 808 and long gaps between the parts", L"travis ?scott|la flame" },
        { "metro boomin", "Metro Boomin", "trap", 130, 150, -1, "minor", "",
          "chords slow-strings,dark-choir,real-celli,dark-pad|lead bell-pluck,felt-piano,tiny-bell,real-realflute,church-bell|bass classic-808,punchy-808,boom-808",
          "0 5; 0 1; 0 5 4 0", "sparse follow", "lead reverb .4|chords reverb .35 tone .35",
          "cinematic strings, eerie bells and an 808 that hits exactly with the kick", L"metro ?boomin|metro" },
        { "playboi carti", "Playboi Carti", "trap", 145, 165, -1, "minor", "",
          "chords supersaw-pad,poly-synth-keys|lead supersaw-lead,hyper-lead,sync-lead,square-lead|bass distorted-808,fuzz-808,growl-808|kick blown-kick,hard-trap-kick",
          "0 5; 0 6; 5 6 0 0", "busy follow", "bass drive .5|lead width .4 reverb .2",
          "bright, buzzing synths on repeat and an 808 distorted until it roars", L"play ?boi ?carti|carti|ken carson|destroy lonely|opium" },
        { "yeat", "Yeat", "trap", 140, 160, -1, "minor", "",
          "chords supersaw-pad,pulse-pad|lead church-bell,fm-bell,sync-lead,supersaw-lead,warble-lead|bass distorted-808,growl-808,fuzz-808",
          "0 1; 0 5; 0 6", "busy follow", "bass drive .45|lead reverb .3",
          "bells and buzzing synths over a huge, distorted 808", L"yeat" },
        { "future", "Future", "trap", 130, 150, -1, "minor", "",
          "chords dark-pad,string-pad|lead real-realflute,bell-pluck,felt-piano,dark-ep|bass classic-808,long-808",
          "0 5; 0 5 3 4", "sparse follow", "lead reverb .35",
          "dark, hypnotic loops, a flute or piano line and a long 808", L"future" },
        { "drake", "Drake", "R&B", 75, 100, -1, "minor", "",
          "kick sub-kick,soft-kick|chords dark-ep,mellow-ep,tape-pad,warm-pad|lead airy-vox,soft-pluck,dreamy-lead,felt-piano|bass smooth-808,sub-808",
          "0 5; 5 3 0 6; 0 3 5 4", "sevenths sparse", "chords tone .25 reverb .35|lead reverb .4 tone .4",
          "muffled, underwater chords, a deep 808 and a lot of empty space", L"drake" },
        { "kanye west", "Kanye West", "hip hop", 80, 105, -1, "minor", "",
          "chords gospel-organ,synth-choir,real-knight,gospel-chord|lead vox-ah,vox-chop,real-violins,real-tstab|bass real-fbass,distorted-808,fat-mono-bass|snare fat-snare,break-snare,big-clap",
          "0 5 3 4; 5 6 0 0; 0 3 5 4", "pulse", "chords drive .1|lead reverb .25",
          "chopped soul voices, gospel organ and choir over hard drums", L"kanye( west)?|ye" },
        { "kendrick lamar", "Kendrick Lamar", "hip hop", 85, 105, -1, "minor", "",
          "chords real-rhodes,dark-pad,real-knight|lead real-sax,real-jazzg,theremin,vox-oo|bass real-dbass,sub-808,distorted-808|kick hard-punchy-kick,boom-bap-kick",
          "0 1; 0 3; 1 4 0 5", "sevenths sparse", "lead reverb .2",
          "hard drums and a menacing low loop, or live jazz with an upright bass", L"kendrick( lamar)?|k ?dot" },
        { "j cole", "J. Cole", "hip hop", 80, 96, -1, "minor", "",
          "chords real-rhodes,real-knight,mellow-ep,real-nylon|lead vox-oo,real-jazzg,real-violins,real-realflute",
          "0 5 3 4; 3 4 0 5; 1 4 0 5", "sevenths sparse", "chords tone .4",
          "warm soul loops, guitar or keys, and simple drums that leave room for words", L"j\\.? ?cole" },
        { "juice wrld", "Juice WRLD", "trap", 75, 85, -1, "minor", "",
          "chords real-nylon,real-clean,airy-pad|lead real-nylon,real-clean,bell-pluck,soft-pluck|bass long-808,warm-808",
          "0 5 2 6; 5 6 0 0; 0 6 5 5", "broken follow", "lead reverb .35 delay .2",
          "a sad guitar loop with wide 808s and light trap drums", L"juice ?w(o)?rld|lil peep" },
        { "lil uzi vert", "Lil Uzi Vert", "trap", 145, 165, -1, "minor", "",
          "chords poly-synth-keys,shimmer-pad|lead chip-lead,bell-lead,square-lead,future-pluck|bass bouncy-808,punchy-808",
          "5 6 0 0; 0 5 2 6", "busy follow", "lead width .3 reverb .25",
          "bright, game-like synth melodies over a bouncing 808", L"lil ?uzi( vert)?|uzi" },
        { "lil baby", "Lil Baby", "trap", 130, 150, -1, "minor", "",
          "chords real-knight,felt-piano,real-nylon|lead real-nylon,felt-piano,real-realflute|bass classic-808,trap-808",
          "0 5; 0 5 3 4", "broken follow", "lead reverb .25",
          "a piano or guitar loop, a clean 808 and quick hats", L"lil ?baby|gunna|lil ?durk" },
        { "young thug", "Young Thug", "trap", 125, 145, -1, "minor", "",
          "chords airy-pad,real-nylon|lead real-nylon,water-pluck,kalimba,koto-pluck|bass bouncy-808,classic-808",
          "0 5; 3 4 0 0", "broken follow", "lead reverb .3 delay .2",
          "light guitars and plucks that float over bouncing 808s", L"young ?thug|thugger" },
        { "21 savage", "21 Savage", "trap", 130, 148, -1, "minor", "",
          "chords dark-choir,slow-strings,dark-pad|lead felt-piano,music-box,church-bell,real-realflute|bass boom-808,classic-808",
          "0 1; 0 5", "sparse follow", "chords reverb .4 tone .3|lead reverb .35",
          "horror-film bells and choirs, very few notes and a deep 808", L"21 ?savage" },
        { "xxxtentacion", "XXXTENTACION", "trap", 70, 90, -1, "minor", "",
          "chords real-nylon,felt-piano,ambient-pad|lead real-nylon,felt-piano,hum|bass fuzz-808,distorted-808|kick lo-fi-kick,blown-kick",
          "0 5 2 6; 0 5", "broken sparse", "chords tone .38 reverb .3",
          "a lonely guitar or piano, lo-fi and close, or an 808 pushed far past its limit", L"xxx ?tentacion|xxx" },
        { "post malone", "Post Malone", "trap", 75, 95, -1, "minor", "",
          "chords real-clean,airy-pad,ambient-pad|lead real-clean,dreamy-lead,soft-pluck|bass smooth-808,long-808",
          "5 6 0 2; 0 5 3 4; 0 4 5 3", "sparse follow", "chords reverb .4|lead reverb .4 delay .25",
          "slow and hazy guitars and pads over a soft 808, close to rock and country", L"post ?malone" },
        { "tyler the creator", "Tyler, the Creator", "hip hop", 80, 110, -1, "dorian", "",
          "chords warble-lead,poly-synth-keys,gospel-chord,chorus-ep|lead brass-lead,real-tstab,warble-lead,organ-lead|bass fat-mono-bass,distorted-bass|snare dirty-fat-snare,break-snare",
          "1 4 0 5; 3 2 1 0; 0 3 1 4", "sevenths", "chords drive .15 width .3",
          "jazzy, slightly out-of-tune synth chords with rough, loud drums", L"tyler,? ?the ?creator|tyler" },
        { "dr dre", "Dr. Dre", "hip hop", 90, 96, -1, "minor", "",
          "chords real-grand,staccato-strings,real-knight|lead whistle-lead,soft-sine-lead,real-vpizz|bass fat-mono-bass,funk-bass,real-pbass|snare fat-snare,clap-snare,short-boom-bap-snare|clap big-clap",
          "0 0; 0 5; 0 0 3 0", "pulse", "lead delay .15|bass drive .1",
          "a short piano or string stab on repeat, a fat bass, a clean loud snare and a high whistling synth", L"dr\\.? ?dre|snoop( dogg?)?|g.?funk|2 ?pac|tupac|nate dogg" },
        { "eminem", "Eminem", "hip hop", 84, 112, -1, "minor", "",
          "chords real-knight,real-harpsi,real-pbass,real-clean|lead real-vpizz,real-harpsi,real-driveg,strings-ensemble|bass real-pbass,real-fbass|snare fat-snare,rock-snare",
          "0 5; 0 6 5 0; 0 3 4 0", "pulse", "chords drive .1",
          "tense piano, harpsichord or guitar in a minor key over plain, hard drums", L"eminem|slim shady|50 ?cent" },
        { "notorious big", "The Notorious B.I.G.", "hip hop", 88, 98, -1, "minor", "",
          "chords real-rhodes,electric-grand,real-clean|lead real-sax,vox-oh,synth-pluck,real-tstab|bass funk-bass,finger-bass",
          "0 3; 3 2 0 0; 1 4 0 0", "sevenths", "chords tone .45",
          "smooth soul and funk loops with a steady boom bap", L"biggie( smalls)?|(the )?notorious b\\.? ?i\\.? ?g\\.?|jay.?z" },
        { "j dilla", "J Dilla", "hip hop", 84, 96, .42, "dorian", "",
          "chords real-rhodes,mellow-ep,real-jazzg,vox-oo|lead real-vibes,real-jazzg,kalimba,real-mute|bass real-fbass,fat-mono-bass,mellow-bass",
          "1 4; 0 3; 3 2 1 0", "sevenths sparse", "chords tone .35",
          "drums that lean off the grid, a warm bass and short chopped soul chords", L"j ?dilla|dilla|madlib|slum village" },
        { "mf doom", "MF DOOM", "hip hop", 84, 98, -1, "minor", "",
          "chords real-rhodes,real-vibes,real-jazzg,lo-fi-keys|lead real-vibes,real-realflute,real-accordion,real-mute|bass upright-bass,real-dbass",
          "1 4; 0 3; 0 5 1 4", "sevenths sparse", "chords tone .32|lead tone .4",
          "dusty jazz and cartoon-like loops, chopped short, over simple drums", L"mf ?doom|doom|wu.?tang( clan)?|nas|dj premier|mobb ?deep" },
        { "timbaland", "Timbaland", "R&B", 95, 118, -1, "minor", "",
          "chords staccato-strings,synth-pluck,real-vpizz|lead vox-eh,real-erhu,pluck-bass,koto-pluck|bass rubber-bass,fat-mono-bass|rim tabla-ring,knock,real-darbuka",
          "0 1; 0 0; 0 5", "offbeat busy", "lead reverb .1",
          "jumpy, syncopated drums with odd percussion, mouth noises and short strings", L"timbaland|missy elliott?" },
        { "pharrell", "Pharrell", "hip hop", 92, 116, -1, "dorian", "",
          "chords funk-clav,bright-ep,real-clean|lead synth-pluck,funk-clav,soft-sine-lead|bass funk-bass,fat-mono-bass|rim knock,side-stick,real-claves|snare tight-snare,short-rock-snare",
          "0 3; 1 4; 3 2 1 0", "sevenths offbeat", "lead reverb .05",
          "very few, dry parts: a clicking drum pattern, a clavinet or synth and jazzy chords", L"pharrell( williams)?|the neptunes|neptunes|n\\.?e\\.?r\\.?d" },
        { "mac miller", "Mac Miller", "hip hop", 75, 100, -1, "major", "",
          "chords real-rhodes,real-grand,chorus-ep|lead real-clean,vibraphone,real-tstab|bass real-fbass,mellow-bass",
          "1 4 0 5; 3 2 1 0; 0 2 3 4", "sevenths sparse", "chords tone .42 reverb .2",
          "soft electric piano, a live bass and an easy, floating feel", L"mac ?miller" },
        { "asap rocky", "A$AP Rocky", "trap", 65, 75, -1, "minor", "",
          "chords vapor-pad,dark-pad,dark-choir|lead vox-oh,airy-vox,dreamy-lead|bass boom-808,long-808",
          "0 5; 0 6", "sparse follow", "chords reverb .5 tone .3|lead reverb .5 delay .3",
          "slowed-down voices, hazy pads and a slow, heavy beat", L"a\\$ap( rocky)?|asap ?rocky" },
        { "pop smoke", "Pop Smoke", "drill", 140, 144, -1, "minor", "",
          "chords slow-strings,dark-choir,real-celli|lead vox-ah,real-vspic,felt-piano|bass drill-808,dirty-drill-808",
          "0 5; 0 5 4 4; 0 1", "sparse follow glide", "chords reverb .35",
          "sliding 808s, dark strings and choir, and drums full of gaps", L"pop ?smoke|fivio( foreign)?|sheff g" },
        { "central cee", "Central Cee", "drill", 140, 144, -1, "minor", "",
          "chords real-nylon,airy-pad,felt-piano|lead real-nylon,vox-oo,real-violin,soft-pluck|bass drill-808,smooth-808",
          "0 5 2 6; 5 6 0 0", "broken follow glide", "lead reverb .35",
          "UK drill drums and sliding 808s under a melodic guitar or vocal loop", L"central ?cee|headie ?one|digga ?d|dave" },
        { "ice spice", "Ice Spice", "drill", 138, 146, -1, "minor", "",
          "chords airy-pad,shimmer-pad|lead vox-chop,bell-pluck,future-pluck|bass drill-808,bouncy-808",
          "5 6 0 0; 0 5 2 6", "sparse follow glide", "lead reverb .35",
          "light, sweet melodies and vocal chops over bouncing drill drums", L"ice ?spice" },
        { "the weeknd", "The Weeknd", "synthwave", 85, 172, -1, "minor", "",
          "chords 80s-pad,poly-synth-keys,dark-pad|lead saw-lead,square-lead,bell-lead,airy-vox|bass 80s-bass,saw-bass",
          "0 2 6 3; 5 6 0 0; 0 5 2 6", "rolling pulse", "lead reverb .35 delay .25|chords width .4 reverb .3",
          "80s drums and a pulsing synth bass, with dark, wide pads and one bright hook", L"the ?week(e)?nd|weeknd|abel tesfaye" },
        { "frank ocean", "Frank Ocean", "R&B", 65, 95, -1, "major", "",
          "chords real-clean,real-organsoft,mellow-ep,ambient-pad|lead real-clean,airy-vox,soft-sine-lead|bass mellow-bass,real-fbass",
          "3 4 2 5; 0 2 3 3; 1 4 0 0", "sevenths sparse broken", "chords reverb .4 tone .45|lead reverb .4",
          "soft guitars or organ, hardly any drums and unexpected, rich chords", L"frank ?ocean" },
        { "sza", "SZA", "R&B", 70, 100, -1, "major", "",
          "chords real-clean,chorus-ep,warm-pad|lead real-nylon,soft-pluck,vox-oo|bass real-fbass,smooth-808",
          "3 4 2 5; 1 4 0 5", "sevenths broken", "chords reverb .3 width .25",
          "dreamy guitar chords, a round bass and slow, crisp drums", L"sza|summer ?walker|kehlani" },
        { "brent faiyaz", "Brent Faiyaz", "R&B", 60, 85, -1, "minor", "",
          "chords chorus-ep,tape-pad,real-clean|lead vox-oh,soft-pluck,real-sax|bass smooth-808,mellow-bass",
          "3 2 1 4; 0 3 1 4", "sevenths sparse", "chords tone .35 reverb .35",
          "slow, dim and warm, with 90s-style chords and very little else", L"brent ?faiyaz|bryson ?tiller|party ?next ?door|daniel ?caesar" },
        { "usher", "Usher", "R&B", 95, 108, -1, "minor", "",
          "chords real-clean,synth-pluck,electric-grand|lead synth-pluck,real-nylon,saw-lead|bass fat-mono-bass,finger-bass",
          "0 5; 5 6 0 0", "pulse", "lead reverb .2",
          "a simple synth or guitar riff, big claps and a bouncing bass", L"usher|chris ?brown|ne-?yo" },
        { "billie eilish", "Billie Eilish", "pop", 85, 135, -1, "minor", "",
          "kick sub-kick,soft-kick|clap finger-snap,dry-snap,soft-clap|chords dark-ep,felt-piano,gentle-pad|lead soft-sine-lead,theremin,hum,felt-piano|bass pure-sub,fat-mono-bass,sine-bass",
          "0 3 4 0; 0 5 3 4; 0 0 3 4", "sparse", "bass drive .15|chords tone .35",
          "quiet and close: a thick bass, finger snaps, very few parts and sudden silence", L"billie( eilish)?|finneas" },
        { "taylor swift", "Taylor Swift", "pop", 85, 170, -1, "major", "",
          "chords real-nylon,steel-guitar,real-grand,warm-pad|lead steel-guitar,synth-pluck,glockenspiel|bass mellow-bass,real-fbass",
          "0 4 5 3; 3 0 4 5; 5 3 0 4", "pulse broken", "chords width .3",
          "four simple chords on guitar, piano or soft synths that build towards the chorus", L"taylor( swift)?|olivia ?rodrigo" },
        { "dua lipa", "Dua Lipa", "disco", 103, 124, -1, "minor", "",
          "chords real-clean,strings-ensemble,electric-grand|lead synth-pluck,real-violins,square-lead|bass funk-bass,real-fbass,slap-bass",
          "0 3 6 2; 0 5 2 6; 5 3 0 4", "octaves offbeat", "chords width .25",
          "a disco beat with a busy bass guitar up front, strings and claps", L"dua ?lipa|sabrina ?carpenter" },
        { "ariana grande", "Ariana Grande", "R&B", 85, 145, -1, "major", "",
          "chords future-chord,real-vpizz,bright-ep|lead bell-pluck,soft-pluck,real-vpizz|bass smooth-808,classic-808",
          "3 4 2 5; 0 2 5 3", "sevenths", "lead reverb .3",
          "light plucked strings or synths over an 808, with stacked voices", L"ariana( grande)?" },
        { "ed sheeran", "Ed Sheeran", "pop", 80, 110, -1, "minor", "",
          "kick soft-kick,real-cajon|clap real-claps,real-cajonslap|chords real-nylon,steel-guitar|lead marimba,real-nylon,real-grand|bass mellow-bass",
          "0 3 5 6; 0 5 2 6; 0 4 5 3", "broken offbeat", "lead reverb .15",
          "a looped acoustic guitar with body taps, and a tropical bounce or a slow waltz", L"ed ?sheeran|shawn ?mendes" },
        { "bruno mars", "Bruno Mars", "funk", 100, 118, -1, "minor", "",
          "chords real-clean,funk-clav,poly-synth-keys|lead brass-section,real-tstab,talk-lead|bass funk-bass,slap-bass,fat-mono-bass",
          "1 4; 0 3; 3 2 1 0", "offbeat sevenths", "chords width .2",
          "tight funk drums, clean guitar chops, horns and a bass that answers the voice", L"bruno ?mars|silk ?sonic|anderson ?\\.?paak" },
        { "michael jackson", "Michael Jackson", "funk", 100, 118, -1, "minor", "",
          "kick punchy-kick,machine-kick|snare gated-snare,fat-snare|chords poly-synth-keys,real-clean,strings-ensemble|lead brass-section,synth-pluck,real-violins|bass funk-bass,80s-bass,fat-mono-bass",
          "0 6 0 6; 0 1 2 1; 5 6 0 0", "pulse offbeat", "snare reverb .2|chords width .3",
          "a dry, steady drum machine, a bass riff that never stops and short synth and guitar answers", L"michael ?jackson|mj|prince" },
        { "rihanna", "Rihanna", "pop", 90, 128, -1, "minor", "",
          "chords supersaw-pad,poly-synth-keys,real-grand|lead synth-pluck,steel-pan,square-lead|bass fat-mono-bass,sub-808",
          "5 3 0 4; 0 5 2 6", "pulse", "chords width .3",
          "big, simple synth chords and drums that hit hard, sometimes with a Caribbean bounce", L"rihanna|beyonc[eé]" },
        { "coldplay", "Coldplay", "rock", 75, 150, -1, "major", "",
          "chords real-grand,real-organsoft,shimmer-pad|lead real-clean,real-grand,real-violins|bass real-pbass",
          "0 4 1 1; 3 0 4 5; 0 4 5 3", "pulse", "chords reverb .35 width .3|lead reverb .45 delay .35",
          "ringing piano or guitar patterns that repeat and grow wider", L"coldplay|u2|imagine ?dragons" },
        { "lady gaga", "Lady Gaga", "house", 118, 128, -1, "minor", "",
          "chords saw-bass,supersaw-pad,rave-stab|lead saw-lead,synth-pluck,vox-eh|bass electro-bass,saw-bass",
          "0 5 2 6; 5 6 0 2", "pulse", "lead width .3|bass drive .15",
          "a hard dance beat, buzzing synths and a big chorus", L"lady ?gaga|kesha|britney( spears)?" },
        { "charli xcx", "Charli XCX", "hyperpop", 120, 145, -1, "major", "",
          "kick click-kick,hard-kick|chords rave-stab,supersaw-pad|lead hyper-lead,sync-lead,square-lead|bass electro-bass,donk-bass",
          "3 4 5 0; 0 4 5 3", "pulse busy", "bass drive .3|lead drive .15",
          "raw club drums, sharp, bright synths and very little reverb", L"charli( ?xcx)?|100 ?gecs|sophie" },
        { "daft punk", "Daft Punk", "house", 110, 124, -1, "minor", "",
          "kick punchy-kick,real-kick|clap house-clap,machine-clap|chords real-clean,electric-grand,house-organ-chord|lead robot-vox,talk-lead,synth-pluck,funk-clav|bass funk-bass,real-fbass,fat-mono-bass",
          "1 4 5 3; 0 5 2 6; 5 1 2 0", "octaves offbeat sevenths", "chords tone .4 width .2|lead reverb .15",
          "a short disco loop, filtered up and down, over a steady kick, with robot voices", L"daft ?punk|justice|cassius|stardust|french ?house" },
        { "avicii", "Avicii", "house", 124, 128, -1, "minor", "",
          "chords real-grand,supersaw-pad,real-nylon|lead supersaw-lead,synth-pluck,real-nylon,saw-lead|bass saw-bass,fat-mono-bass|kick big-room-kick,punchy-kick",
          "0 5 2 6; 5 3 0 4; 0 2 6 3", "pulse", "lead reverb .3 delay .2 width .4|chords width .3",
          "a folk-like melody you can sing, first on piano or guitar and then on huge bright synths", L"avicii|kygo|swedish house mafia" },
        { "skrillex", "Skrillex", "dubstep", 138, 150, -1, "minor", "",
          "lead vox-chop,screamer-lead,hyper-lead|bass growl-bass,neuro-bass,talk-lead|snare dubstep-snare,dirty-fat-snare",
          "5 6 0 0; 0 5 2 6", "busy", "bass drive .4|lead reverb .3",
          "sweet chopped voices first, then a bass that growls and talks with every hit different", L"skrillex|excision|subtronics|virtual ?riot" },
        { "deadmau5", "deadmau5", "house", 126, 128, -1, "minor", "",
          "chords pulse-pad,sweep-pad,square-pad|lead square-pluck,arp-pluck,analog-pluck,pulse-lead|bass electro-bass,saw-bass,sine-bass",
          "0 5 2 6; 5 4 0 0; 3 4 5 5", "arp", "lead delay .35 reverb .3|chords reverb .3",
          "one synth pattern that opens up very slowly over many bars", L"deadmau5|dead ?mau ?5|deadmaus|eric ?prydz" },
        { "fred again", "Fred again..", "UK garage", 126, 138, -1, "minor", "",
          "chords real-knight,felt-piano,warm-pad|lead vox-oh,vox-chop,airy-vox|bass reese-bass,sub-pluck",
          "5 3 0 4; 0 5 2 6; 3 4 5 5", "sevenths", "chords reverb .35|lead reverb .4 delay .3",
          "voice clips turned into melodies, with emotional piano and skipping club drums", L"fred ?again|disclosure|overmono" },
        { "flume", "Flume", "trap", 85, 150, -1, "major", "",
          "chords supersaw-pad,future-chord,sweep-pad|lead vox-pluck,hyper-lead,water-pluck,glitch|bass growl-808,reese-bass",
          "3 4 5 2; 5 4 3 0", "sparse", "chords width .5|lead reverb .25",
          "swelling, side-chained synth chords, off-beat drums and glitchy noises", L"flume|odesza|san ?holo|illenium" },
        { "marshmello", "Marshmello", "trap", 135, 150, -1, "major", "",
          "chords supersaw-pad,future-chord|lead bell-lead,future-pluck,square-lead,supersaw-lead|bass trap-808,saw-bass",
          "3 4 5 2; 0 4 5 3", "pulse", "lead width .35 reverb .25",
          "happy, simple melodies on bright synths with trap drums", L"marsh ?mello|alan ?walker|the ?chainsmokers|chainsmokers|zedd" },
        { "calvin harris", "Calvin Harris", "house", 120, 128, -1, "minor", "",
          "chords real-grand,supersaw-pad,real-clean|lead supersaw-lead,synth-pluck,saw-lead|bass fat-mono-bass,funk-bass",
          "5 3 0 4; 0 5 2 6", "pulse", "lead width .35 reverb .25",
          "piano chords, a big synth hook and a clean, loud dance beat", L"calvin ?harris|david ?guetta|robin ?schulz" },
        { "martin garrix", "Martin Garrix", "house", 126, 130, -1, "minor", "",
          "kick big-room-kick,short-big-room-kick,hardstyle-kick|chords supersaw-pad|lead donk-bass,sync-lead,supersaw-lead,arp-pluck|bass sub-pluck,saw-bass",
          "0 0; 5 3 0 4", "busy", "lead reverb .2 width .3",
          "a long build, then a drop with little more than a giant kick and one bouncing lead", L"martin ?garrix|hardwell|ti[eë]sto|big ?room" },
        { "aphex twin", "Aphex Twin", "drum and bass", 90, 170, -1, "dorian", "",
          "chords ambient-pad,glass-pad,real-knight|lead warble-lead,toy-piano,acid-lead,felt-piano|bass acid-bass,sine-bass|kick machine-kick,dirty-machine-kick",
          "3 2 0 0; 0 3; 5 4 2 0", "sevenths sparse", "chords reverb .45|lead reverb .3 delay .2",
          "soft, slightly out-of-tune pads against nervous, chopped-up drums", L"aphex ?twin|boards ?of ?canada|squarepusher" },
        { "burial", "Burial", "UK garage", 130, 140, -1, "minor", "",
          "chords ambient-pad,dark-pad,tape-pad|lead airy-vox,vox-oh,whisper-pad|bass pure-sub,reese-bass|clap woody-rim,lo-fi-clap",
          "0 5; 5 4 0 0", "sparse", "chords reverb .55 tone .3|lead reverb .6 tone .4",
          "crackling, ghostly garage drums, lost voices and a deep bass", L"burial" },
        { "prodigy", "The Prodigy", "drum and bass", 130, 150, -1, "minor", "",
          "kick hard-punchy-kick,dirty-machine-kick|snare break-snare,dirty-fat-snare|chords rave-stab,tension-stab|lead acid-lead,siren,screamer-lead|bass distorted-bass,acid-bass",
          "0 1; 0 0", "busy", "bass drive .4|lead drive .3",
          "loud break drums, distorted synths and rave stabs", L"(the )?prodigy|chemical ?brothers" },
        { "kavinsky", "Kavinsky", "synthwave", 85, 110, -1, "minor", "",
          "bass 80s-bass,saw-bass|chords dark-pad,80s-pad|lead robot-vox,saw-lead,sync-lead",
          "0 5 3 4; 0 0 5 6", "rolling", "bass drive .15|lead reverb .3",
          "slow, dark 80s synths, a steady machine beat and a robot voice", L"kavinsky|m83|depeche ?mode" },
        { "chase and status", "Chase & Status", "drum and bass", 172, 176, -1, "minor", "",
          "bass reese-bass,growl-bass,neuro-bass|chords dark-pad,real-violins|lead vox-eh,siren,screamer-lead",
          "0 5; 0 1", "sparse", "bass drive .3",
          "rolling drums at full speed and a rough, heavy bass", L"chase ?(and|&) ?status|pendulum|sub ?focus|netsky" },
        { "charlotte de witte", "Charlotte de Witte", "techno", 132, 140, -1, "phrygian", "",
          "bass techno-bass,rolling-bass,acid-bass|lead acid-lead,vox-oh,rave-stab",
          "0 0; 0 1", "sparse", "lead delay .35 reverb .35",
          "a pounding kick, an acid line and dark, single-note stabs", L"charlotte ?de ?witte|amelie ?lens|carl ?cox|adam ?beyer" },
        { "bad bunny", "Bad Bunny", "reggaeton", 88, 100, -1, "minor", "",
          "chords airy-pad,real-clean,vapor-pad|lead soft-pluck,real-clean,dreamy-lead,steel-pan|bass smooth-808,long-808",
          "0 5 2 6; 5 6 0 0", "sparse offbeat", "lead reverb .35 delay .2",
          "dembow drums with trap 808s and a hazy, sad melody", L"bad ?bunny|rauw ?alejandro|feid" },
        { "daddy yankee", "Daddy Yankee", "reggaeton", 94, 100, -1, "minor", "",
          "chords brass-stab,synth-pluck,orchestra-hit|lead real-nylon,synth-pluck,square-lead|bass rubber-bass,warm-808",
          "0 1; 0 5 4 0", "offbeat", "lead reverb .1",
          "a hard dembow, short stabs and a short riff that repeats", L"daddy ?yankee|don ?omar|j ?balvin|karol ?g|ozuna|maluma" },
        { "burna boy", "Burna Boy", "afro", 96, 112, -1, "major", "",
          "chords real-clean,real-rhodes,organ-pad|lead real-sax,real-clean,vox-oh|bass real-fbass,rubber-bass",
          "0 3 4 3; 5 3 0 4", "offbeat sevenths", "lead reverb .2",
          "layers of percussion, a bouncing bass, guitar licks and warm chords", L"burna ?boy|wizkid|davido|rema|ayra ?starr|asake" },
        { "tyla", "Tyla", "amapiano", 108, 118, -1, "minor", "",
          "chords mellow-ep,warm-pad|lead soft-pluck,airy-vox,real-realflute|bass log-drum,deep-log-drum",
          "1 4 0 5; 5 3 0 4", "sevenths offbeat", "lead reverb .35",
          "a soft log drum, shakers and smooth pop chords", L"tyla|kabza( de small)?|dj ?maphorisa" },
        { "bob marley", "Bob Marley", "reggae", 70, 80, -1, "major", "",
          "chords drawbar-organ,real-clean|lead real-clean,organ-lead,real-harmonica|bass dub-bass,real-fbass",
          "0 3; 0 4 5 3; 0 3 4 0", "offbeat", "chords delay .15",
          "the drum on the third beat, off-beat guitar and organ chops and a melodic bass", L"bob ?marley|the ?wailers" },
        { "hans zimmer", "Hans Zimmer", "cinematic", 60, 100, -1, "minor", "",
          "chords real-celli,real-violins,cinematic-pad,real-organ|lead real-horn,real-violin,real-grand,real-celli|bass real-bbass,real-celli",
          "0 2 6 3; 0 5 2 6; 5 6 0 0", "pulse", "chords reverb .5 width .4|lead reverb .5",
          "a few chords repeated while more strings and brass join, until it's enormous", L"hans ?zimmer|john ?williams|ludwig ?g[oö]ransson" },
        { "nujabes", "Nujabes", "hip hop", 85, 98, -1, "major", "",
          "chords real-grand,real-rhodes,real-harp|lead real-realflute,real-sax,real-grand,real-trumpet|bass real-dbass,upright-bass",
          "3 2 1 4; 1 4 0 5; 0 5 3 4", "sevenths broken", "chords reverb .2|lead reverb .3",
          "gentle jazz piano and flute over soft hip hop drums", L"nujabes" },
        { "joji", "Joji", "lofi", 70, 90, -1, "minor", "",
          "chords real-knight,felt-piano,tape-pad|lead real-violins,airy-vox,real-clean|bass smooth-808,mellow-bass",
          "5 6 0 2; 3 4 5 0", "sevenths sparse", "chords tone .35 reverb .35",
          "a lonely piano, lo-fi drums and strings that arrive late", L"joji|lil ?yachty|steve ?lacy" },
        { "tame impala", "Tame Impala", "rock", 100, 120, -1, "major", "",
          "kick real-kick,punchy-kick|snare real-snaretight,break-snare|chords chorus-ep,poly-synth-keys,sweep-pad|lead warble-lead,real-clean,saw-lead|bass real-pbass,funk-bass",
          "1 4 0 5; 3 2 1 0; 0 5 1 3", "sevenths pulse", "chords width .5 reverb .3|lead delay .3 reverb .35",
          "a swirling phase over everything, a melodic bass and tight, squashed drums", L"tame ?impala|mgmt" },
        { "gorillaz", "Gorillaz", "hip hop", 88, 125, -1, "minor", "",
          "chords reed-piano,harmonium,mellow-ep|lead real-harmonica,reed-wind,synth-pluck|bass dub-bass,fat-mono-bass",
          "0 3; 0 5 3 0", "offbeat", "lead reverb .15",
          "a lazy hip hop beat with a dub bass and odd, wheezing keyboards", L"gorillaz" },
        { "nirvana", "Nirvana", "rock", 84, 120, -1, "minor", "",
          "chords real-driveg,power-chord|lead real-clean,real-driveg|bass real-pbass,distorted-bass",
          "0 3 2 5; 0 5 2 3", "pulse", "chords drive .4 width .4",
          "a quiet verse with clean guitar and a chorus of four loud, distorted chords", L"nirvana|foo ?fighters|green ?day" },
        { "metallica", "Metallica", "metal", 95, 200, -1, "minor", "",
          "bass real-pbass|chords real-driveg,power-chord|lead real-driveg,real-nylon",
          "0 1; 0 0 6 5; 0 5 6 0", "busy pulse", "chords drive .5 width .4",
          "muted, galloping guitar riffs locked to the kick drum", L"metallica|slayer|megadeth|slipknot" },
        { "acdc", "AC/DC", "rock", 110, 135, -1, "major", "",
          "chords real-driveg,crunch-guitar|lead real-driveg|bass real-pbass",
          "0 3 0 4; 0 6 3 0", "pulse", "chords drive .3",
          "a dead simple beat, a steady bass and open guitar chords with gaps between", L"ac ?/? ?dc|guns ?n'? ?roses|led ?zeppelin|queen" },
        { "arctic monkeys", "Arctic Monkeys", "rock", 80, 140, -1, "minor", "",
          "chords real-driveg,real-clean|lead real-clean,real-driveg|bass real-pbass,fat-mono-bass",
          "0 5 3 4; 0 0 5 6", "pulse", "chords drive .25|lead reverb .2",
          "a slow, heavy, bluesy guitar riff with a stomping beat", L"arctic ?monkeys|the ?neighbou?rhood|the ?strokes|the ?black ?keys|white ?stripes" },
        { "linkin park", "Linkin Park", "rock", 95, 125, -1, "minor", "",
          "chords real-driveg,power-chord,real-grand|lead real-grand,synth-pluck,strings-ensemble|bass real-pbass",
          "0 5 2 6; 5 6 0 0", "pulse", "chords drive .45 width .4",
          "a small piano or synth pattern, then a wall of guitars", L"linkin ?park|evanescence" },
        { "stevie wonder", "Stevie Wonder", "funk", 90, 116, -1, "dorian", "",
          "chords funk-clav,real-rhodes|lead real-harmonica,brass-section,real-tstab|bass fat-mono-bass,funk-bass",
          "0 3; 1 4 0 3", "offbeat sevenths busy", "",
          "a clavinet riff, a synth bass, bright horns and rich chords", L"stevie ?wonder|james ?brown|earth,? ?wind( and| &) ?fire" },
        { "kordhell", "Kordhell", "phonk", 125, 160, -1, "minor", "",
          "lead phonk-cowbell,buzz-pluck|bass phonk-808,fuzz-808|kick blown-kick,hard-kick",
          "0 0; 0 1", "busy follow", "bass drive .5|lead drive .4",
          "a distorted cowbell melody and a kick so loud that everything else ducks", L"kord ?hell|dvrst|ghostemane" },
        { "c418", "C418", "cinematic", 60, 90, -1, "major", "",
          "chords felt-piano,ambient-pad,gentle-pad|lead felt-piano,soft-mallet,music-box|bass pure-sub",
          "3 0; 0 2 3 0; 3 4 2 5", "sevenths sparse", "chords reverb .5|lead reverb .5 delay .2",
          "a few soft piano notes, long pauses and quiet pads", L"c ?418|minecraft" },
    };
    return rows;
}

// well-known songs: whose style they're in, how fast, in which key when it's known for sure, and what makes them
struct Song
{
    const wchar_t* title;
    const char* artist;
    double bpm;
    const char *key, *why;
};
const std::vector<Song>& songs()
{
    static const std::vector<Song> list {
        { L"blinding lights", "the weeknd", 171, "F minor", "a racing beat for a slow feel, a bright synth hook and a rolling bass" },
        { L"starboy", "the weeknd", 186, "A minor", "a dry, hard beat under dark synth chords" },
        { L"save your tears", "the weeknd", 118, "C major", "a bouncing 80s beat and soft, bright synths" },
        { L"die for you", "the weeknd", 134, "", "slow R&B drums with wide, sad pads" },
        { L"sicko mode", "travis scott", 155, "", "three beats in one song, each darker than the last" },
        { L"goosebumps", "travis scott", 130, "", "a woozy, high synth loop over a deep 808" },
        { L"fe!n", "travis scott", 148, "", "a buzzing synth loop and a hard 808" },
        { L"humble", "kendrick lamar", 150, "", "two menacing piano notes over an 808" },
        { L"not like us", "kendrick lamar", 101, "", "bouncing West Coast drums and short, sharp strings" },
        { L"all the stars", "kendrick lamar", 97, "", "wide pads and an easy, uplifting beat" },
        { L"god'?s plan", "drake", 77, "", "a soft, repeating synth line and a slow trap beat" },
        { L"hotline bling", "drake", 135, "", "a cheap little drum machine and a warm organ" },
        { L"one dance", "drake", 104, "", "a relaxed afro beat with piano chords" },
        { L"levels", "avicii", 126, "C# minor", "one big synth melody over four chords" },
        { L"wake me up", "avicii", 124, "B minor", "a folk guitar that turns into a dance track" },
        { L"get lucky", "daft punk", 116, "F# minor", "four chords round and round on a funk guitar and a live bass" },
        { L"one more time", "daft punk", 123, "", "a chopped disco horn loop and a steady kick" },
        { L"around the world", "daft punk", 121, "", "one bass riff that never stops" },
        { L"bad guy", "billie eilish", 135, "G minor", "a sneaking bass line, finger snaps and nearly nothing else" },
        { L"shape of you", "ed sheeran", 96, "C# minor", "a marimba riff with a tropical bounce" },
        { L"uptown funk", "bruno mars", 115, "D minor", "tight funk drums, a bass riff and horns" },
        { L"billie jean", "michael jackson", 117, "F# minor", "a dry drum machine and a walking bass riff" },
        { L"old town road", "lil baby", 136, "", "a banjo loop over a trap beat" },
        { L"lucid dreams", "juice wrld", 84, "F# minor", "a sad plucked guitar with soft trap drums" },
        { L"nightcall", "kavinsky", 91, "", "slow, dark 80s synths and a robot voice" },
        { L"strobe", "deadmau5", 128, "", "one synth pattern that grows for minutes" },
        { L"animals", "martin garrix", 128, "", "a long build and a drop with a kick and a plucked lead" },
        { L"titanium", "calvin harris", 126, "", "a clean guitar figure that opens into huge synths" },
        { L"closer", "marshmello", 95, "G# major", "simple synth chords and a small, sung melody" },
        { L"faded", "marshmello", 90, "D# minor", "a lonely piano, then a wide synth hook" },
        { L"sandstorm", "martin garrix", 136, "B minor", "a rapid-fire synth riff on one note after another" },
        { L"smells like teen spirit", "nirvana", 117, "F minor", "four loud guitar chords after a quiet verse" },
        { L"seven nation army", "arctic monkeys", 124, "E minor", "one low riff and a stomping drum" },
        { L"do i wanna know", "arctic monkeys", 85, "G minor", "a slow, heavy guitar riff and stomps" },
        { L"sweater weather", "arctic monkeys", 124, "", "a clean, hazy guitar over a steady beat" },
        { L"take on me", "kavinsky", 169, "A major", "a racing drum machine and a bright synth riff" },
        { L"blue monday", "kavinsky", 130, "", "a stuttering kick and a machine-like bass" },
        { L"midnight city", "kavinsky", 105, "", "a crying synth hook, wide pads and a gated snare" },
        { L"still d\\.?r\\.?e\\.?", "dr dre", 93, "A minor", "a short piano chord on every eighth note, with strings" },
        { L"in da club", "eminem", 90, "", "sharp orchestra stabs and hand claps" },
        { L"lose yourself", "eminem", 171, "D minor", "a chugging guitar, tense piano and pounding drums" },
        { L"shook ones", "mf doom", 94, "", "a cold, dark loop over dusty drums" },
        { L"dior", "pop smoke", 142, "", "sliding 808s and a dark, wailing loop" },
        { L"gasolina", "daddy yankee", 96, "", "a hard dembow and siren-like synths" },
        { L"despacito", "daddy yankee", 89, "B minor", "a nylon guitar and a slow reggaeton beat" },
        { L"calm down", "burna boy", 107, "", "a soft guitar pluck and a light afro beat" },
        { L"water", "tyla", 117, "", "smooth chords and a soft log drum" },
        { L"espresso", "dua lipa", 104, "", "a light funk guitar and an easy disco beat" },
        { L"levitating", "dua lipa", 103, "B minor", "a bouncing disco bass and claps" },
        { L"don'?t start now", "dua lipa", 124, "B minor", "a busy disco bass guitar, strings and cowbell" },
        { L"mask off", "future", 150, "", "a flute loop over a slow trap beat" },
        { L"xo tour llif3", "lil uzi vert", 155, "", "a sad, floating synth line and a heavy 808" },
        { L"magnolia", "playboi carti", 163, "", "a bouncing bass and a small flute-like loop" },
        { L"no role modelz", "j cole", 100, "", "a soul voice loop and simple drums" },
        { L"rockstar", "post malone", 160, "G minor", "a dark, slow pad and a deep 808" },
        { L"sunflower", "post malone", 90, "D major", "a warm, wobbly synth and a gentle beat" },
        { L"stronger", "kanye west", 104, "", "a robotic voice loop and hard drums" },
        { L"runaway", "kanye west", 87, "", "one high piano note, over and over, then a huge beat" },
        { L"flashing lights", "kanye west", 90, "", "nervous strings and a warm synth" },
        { L"viva la vida", "coldplay", 138, "G# major", "pulsing strings and a big bass drum" },
        { L"clocks", "coldplay", 131, "", "a falling piano pattern that repeats" },
        { L"yellow", "coldplay", 87, "B major", "ringing guitars and a slow beat" },
        { L"circles", "post malone", 120, "C major", "a strummed guitar and a soft disco beat" },
        { L"as it was", "dua lipa", 174, "A major", "a racing 80s drum machine with a small, sad bell-like melody" },
        { L"interstellar", "hans zimmer", 96, "", "a pipe organ that repeats and grows" },
        { L"the less i know the better", "tame impala", 117, "", "a bass riff up front and hazy synths" },
        { L"murder in my mind", "kordhell", 120, "", "a distorted cowbell melody and a crushing kick" },
        { L"sweden", "c418", 85, "", "a few soft piano notes with long pauses" },
    };
    return list;
}
} // namespace

StringArray Style::soundsFor (const String& role) const
{
    for (auto& [r, ids] : sounds)
        if (r == role)
            return ids;
    return {};
}

const std::vector<Style>& genreStyles()
{
    static const std::vector<Style> list = [] { std::vector<Style> v; for (auto& r : genreRows()) v.push_back (styleOf (r)); return v; }();
    return list;
}
const Style* genreStyle (const String& tag)
{
    for (auto& s : genreStyles())
        if (s.id.equalsIgnoreCase (tag))
            return &s;
    return nullptr;
}

const std::vector<Style>& artistStyles()
{
    static const std::vector<Style> list = []
    {
        std::vector<Style> v;
        for (auto& r : artistRows())
        {
            auto s = styleOf (r);
            // the drums of the kind of music they really make, when the map knows it
            if (const auto known = musicCalled (s.name, true))
            {
                const auto& k = known->style;
                s.kind = known->kind;
                s.genre = k.genre;
                s.grooves = k.grooves;
                if (s.swing < 0)
                    s.swing = k.swing;
                for (auto& [role, ids] : k.sounds)
                    if (s.soundsFor (role).isEmpty())
                        s.sounds.emplace_back (role, ids);
            }
            if (const auto* g = genreStyle (s.genre))
            {
                if (s.grooves.empty())
                    s.grooves = g->grooves;
                for (auto& [role, ids] : g->sounds)
                    if (s.soundsFor (role).isEmpty())
                        s.sounds.emplace_back (role, ids);
                if (s.chords.empty())
                    s.chords = g->chords;
                if (s.feel.isEmpty())
                    s.feel = g->feel;
                if (s.mix.isEmpty())
                    s.mix = g->mix;
            }
            v.push_back (std::move (s));
        }
        return v;
    }();
    return list;
}

namespace
{
// Where the text names it as an example; {0, 0}: it doesn't. A bare word such as "future", "water" or "closer" isn't one.
std::pair<int, int> namedAt (const String& t, const std::wstring& name, bool song = false)
{
    // (titles that are ordinary words too: only as "the song X", in quotes or "X by ...")
    static const std::wregex word (L"^(water|closer|animals|clocks|yellow|circles|runaway|faded|stronger|espresso|sweden|calm down|magnolia|humble|dior|strobe|titanium|sunflower|levels|rockstar|runaway|faded|as it was|interstellar|starboy|dna)$");
    if (song && std::regex_match (name, word))
    {
        const std::wstring in (t.toWideCharPointer());
        std::wsmatch x;
        if (std::regex_search (in, x, std::wregex (L"(?:\\b(?:song|track) \"?|\")(" + name + L")\\b|\\b(" + name + L")\"? by \\w", std::regex::ECMAScript | std::regex::icase)))
        {
            const size_t g = x[1].matched ? 1 : 2;
            return { static_cast<int> (x.position (g)), static_cast<int> (x.length (g)) };
        }
        return { 0, 0 };
    }
    static std::map<std::wstring, std::vector<std::wregex>> cache; // (message thread only)
    auto it = cache.find (name);
    if (it == cache.end())
    {
        const auto n = L"((?:the song |the track |the artist |song )?\"?(?:" + name + L")\"?)(?:'s|s')?";
        std::vector<std::wregex> v;
        const auto add = [&v] (const std::wstring& re) { v.emplace_back (re, std::regex::ECMAScript | std::regex::icase); };
        add (L"\\b(?:like|alike|similar to|inspired by|style of|styles? (?:as|from)|vibes? (?:of|from)|feels? (?:of|like)|sounds? (?:of|from|like)|by|from|as|ala|\u00e0 la|a la|reminds me of|fan of|love|recreate|remake|copy|channel) (?:something by |a )?" + n + L"(?![\\w'])");
        add (L"(?:^|\\b(?:an?|some|my|this|the|with|more|of|is|does|do|did|who is|what'?s|how|tempo of|bpm of|key of) )" + n
             + L" (?:type|style|styled|inspired|ish|vibes?|beats?|drums?|kit|melod(?:y|ies)|chords?|bass(?: ?line)?|808s?|sounds?|leads?|synths?|pads?|song|track|instrumental|remix|make|makes|produce|use|uses|sound|in|\\?|$)");
        if (! song || name.size() > 7) // ("how does X make beats", "what makes X special", "what bpm is X")
            add (L"^(?:how|what|why|which|explain|describe|tell me)\\b.*\\b" + n + L"(?![\\w'])");
        it = cache.emplace (name, std::move (v)).first;
    }
    const std::wstring w (t.toWideCharPointer());
    std::wsmatch m;
    for (auto& re : it->second)
        if (std::regex_search (w, m, re))
            return { static_cast<int> (m.position (1)), static_cast<int> (m.length (1)) };
    return { 0, 0 };
}
} // namespace

std::optional<Style>& heardStyle()
{
    static std::optional<Style> s;
    return s;
}

namespace
{
// where a text means the song that was listened to: the whole of "like that song"
std::pair<int, int> heardAt (const String& text)
{
    if (! heardStyle())
        return { 0, 0 };
    // its name, when that's long enough to be no accident
    if (const auto& n = heardStyle()->name; n.length() > 4)
        if (const int i = text.indexOfIgnoreCase (n); i >= 0)
            return { i, n.length() };
    static const std::wregex asked (L"\\b(make|making|create|give|write|do|build|produce|turn|change|get|want|need|add|change|sounds?|feels?|something|beat|drums?|bass|chords?|melody|loop|track|remake|recreate)\\b", std::regex::icase);
    static const std::wregex it (L"\\b(?:like|as|similar to|inspired by|based on|in the (?:style|feel|vibe|spirit) of|with the (?:feel|vibe|sound|style) of|the (?:feel|vibe|sound|style) of|closer to|remake|recreate|copy) "
                                L"((?:the|that|this|my) (?:(?:mp3|audio|dropped|last|heard) )?(?:song|track|tune|one|file|mp3|recording|audio|music)(?: (?:i|you|we) (?:just )?(?:sent|dropped|gave|heard|played|added|listened to|shared)(?: you)?)?"
                                L"|(?:what|the one) (?:i|you|we) (?:just )?(?:sent|dropped|gave|heard|played|added|listened to)(?: you)?|it|that|this)(?= ?(?:$|[,.!?]|but|and|with|please|at|in|only|just|though))", std::regex::icase);
    const std::wstring w (text.toWideCharPointer());
    std::wsmatch m;
    if (std::regex_search (w, m, it) && std::regex_search (w, asked))
        return { static_cast<int> (m.position (1)), static_cast<int> (m.length (1)) };
    return { 0, 0 };
}
} // namespace

std::optional<Example> exampleIn (const String& text)
{
    Style found;
    String title, why;
    std::pair<int, int> at { 0, 0 };
    const auto artist = [] (const String& id) -> const Style*
    {
        for (auto& s : artistStyles())
            if (s.id == id)
                return &s;
        return nullptr;
    };
    double bpm = 0;
    String key;
    const auto heard = heardAt (text);
    if (heard.second > 0)
    {
        at = heard;
        found = *heardStyle();
    }
    for (auto& s : songs())
        if (heard.second > 0)
            break;
        else         if (const auto p = namedAt (text, s.title, true); p.second > at.second)
            if (const auto* a = artist (s.artist))
            {
                at = p;
                found = *a;
                title = text.substring (p.first, p.first + p.second).unquoted();
                bpm = s.bpm;
                key = s.key;
                why = String::fromUTF8 (s.why);
            }
    if (title.isEmpty() && heard.second == 0)
        for (size_t i = 0; i < artistRows().size(); ++i)
            if (const auto p = namedAt (text, artistRows()[i].re); p.second > at.second)
            {
                at = p;
                found = artistStyles()[i];
                // (one of several names in that style: "Gunna")
                const auto name = text.substring (p.first, p.first + p.second).trim();
                if (! found.name.containsIgnoreCase (name) && ! name.containsIgnoreCase (found.id))
                {
                    String n;
                    bool up = true;
                    for (auto c : name)
                    {
                        n << String::charToString (up ? juce::CharacterFunctions::toUpperCase (c) : c);
                        up = c == ' ' || c == '-' || c == '.';
                    }
                    found.name = n;
                }
            }
    // the map of music knows many more, and closer: "Ken Carson" is no Playboi Carti
    if (heard.second == 0 && title.isEmpty())
        if (const auto known = musicNamed (text); known && known->length >= at.second)
        {
            const bool same = at.second > 0 && known->artist && std::any_of (artistStyles().begin(), artistStyles().end(), [&] (auto& s) { return s.name.equalsIgnoreCase (known->name); });
            // (the main genres keep their own beats)
            if (! same && (known->artist || genreStyle (known->name.toLowerCase()) == nullptr))
            {
                at = { known->start, known->length };
                found = known->style;
            }
        }
    if (at.second == 0)
        return std::nullopt;
    // ("dark trap beat" is a name for dark trap: the beat is still asked for)
    if (title.isEmpty())
        for (auto* w : { " type beats", " type beat", " beats", " beat" })
            if (text.substring (at.first, at.first + at.second).endsWithIgnoreCase (w))
            {
                at.second -= String (w).length();
                break;
            }
    if (title.isNotEmpty())
    {
        found.lo = found.hi = bpm;
        found.why = why;
        if (key.isNotEmpty())
        {
            found.key = model::keyIndex (key.upToFirstOccurrenceOf (" ", false, false)).value_or (9);
            found.scale = key.fromFirstOccurrenceOf (" ", false, false);
        }
        for (auto p : { "the song ", "the track ", "song " })
            if (title.startsWithIgnoreCase (p))
                title = title.substring (String (p).length());
        String n;
        bool up = true;
        for (auto c : title)
        {
            n << String::charToString (up ? juce::CharacterFunctions::toUpperCase (c) : c);
            up = c == ' ';
        }
        title = n;
    }
    Example x { found, title, {} };
    // ("like the song X": a beat, not a song)
    auto head = text.substring (0, at.first).trimEnd(), tail = text.substring (at.first + at.second);
    if (head.endsWithChar ('"') || head.endsWithChar ('\''))
    {
        head = head.dropLastCharacters (1).trimEnd();
        tail = tail.trimCharactersAtStart ("\"'");
    }
    for (auto* w : { " the song", " the track", " song", " track", " the artist" })
        if (head.endsWithIgnoreCase (w))
        {
            head = head.dropLastCharacters (String (w).length());
            break;
        }
    // ("X by its artist")
    if (title.isNotEmpty())
        if (const auto by = tail.trimStart(); by.startsWithIgnoreCase ("by "))
            tail = std::regex_replace (std::wstring (by.toWideCharPointer()), std::wregex (L"^by (the )?[^ ]+( (weeknd|scott|punk|lamar|west|swift|harris|garrix|monkeys|impala|zimmer|lipa|malone|eilish|sheeran|mars|jackson|wrld|cole|dre|bunny|yankee|boy|baby|carti|uzi vert))?", std::regex::icase), L"").c_str();
    x.rest = (head + " " + found.genre + tail).trim();
    return x;
}

StringArray goodSounds (const String& category)
{
    static std::map<String, StringArray> byCategory; // (message thread only)
    if (byCategory.empty())
        for (auto* list : { &genreStyles(), &artistStyles() })
            for (auto& s : *list)
                for (auto& [role, ids] : s.sounds)
                    for (auto& id : ids)
                        if (const auto* x = model::SoundCatalog::builtIn().find (id))
                            byCategory[x->cat].addIfNotAlreadyThere (id);
    const auto it = byCategory.find (category);
    return it != byCategory.end() ? it->second : StringArray();
}

String roleOf (const String& category)
{
    static const std::map<String, const char*> roles { { "Kicks", "kick" }, { "Snares", "snare" }, { "Claps", "clap" }, { "Rims & Snaps", "rim" }, { "Hats", "hat" }, { "Open Hats", "openhat" }, { "Percussion", "shaker" }, { "Toms", "tom" }, { "Cymbals", "crash" },
                                                       { "Bass", "bass" }, { "808s", "bass" }, { "Pads", "chords" }, { "Keys", "chords" }, { "Chords & Stabs", "chords" }, { "Strings & Brass", "lead" }, { "Leads", "lead" }, { "Plucks", "lead" }, { "Mallets & Bells", "lead" }, { "Vox", "lead" } };
    const auto it = roles.find (category);
    return it != roles.end() ? it->second : "";
}
} // namespace bb::assistant
