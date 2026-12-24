#include "assistant/HelperMeaning.h"

#include "assistant/HelperCommands.h"
#include "assistant/HelperWords.h"
#include "assistant/MusicMap.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"

#include <algorithm>
#include <cmath>

namespace bb::assistant
{
namespace
{
using namespace words;
using juce::StringArray;

constexpr auto instrumentRe = L"\\b((?:real |acoustic |electric |nylon |bass |jazz |upright |grand |solo |string |french |pan |hand |finger )?"
                              L"(?:violins?|strings?|string section|cellos?|violas?|orchestra|flutes?|guitars?|pianos?|rhodes|wurlitzer|organs?|trumpets?|trombones?|tubas?|sax(?:ophone)?s?|brass|horns?|choirs?|harps?|harpsichord|marimba|kalimba|bells?|vibraphone|vibes|xylophone|glockenspiel|music box|"
                              L"clarinet|oboe|bassoon|harmonica|accordion|banjo|ukulele|sitar|koto|mandolin|steel ?drums?|steel ?pan|tambourines?|shakers?|cow ?bells?|congas?|bongos?|triangle|cymbals?|crash(?:es)?|ride|toms?|rim ?shots?|rims?|snares?|claps?|finger ?snaps?|wood ?blocks?|claves?|timpani|"
                              L"gongs?|whistles?|risers?|djembe|cabasa|guiro|maracas?|vox|plucks?|808s?|tablas?|cajon|synth brass|theremin|celesta|recorder|bagpipes?|double bass))\\b";
constexpr auto wantRe = L"\\b(want|need|needs|would like|'d like|'d love|would love|love|wish|could|should|can|let|lets|let's|give|make|put|add|bring|try|get|please|how about|what about|more|less|would be|deserves?|ought|must|has to|have to|missing|miss|maybe|imagine|go|take|turn|set)\\b";
constexpr auto lessRe = L"\\b(keeps?|less|no|not|without|remove|too (much|many|heavy|strong|wet|crunchy|fuzzy|dirty|distorted|gritty|rough|echoey)|way too|drop|kill|cut|take (off|out|away)|lower|reduce|dial (it )?(back|down)|get rid|do not|turn off|lose|ditch|strip|dry|back off|tone down|turn down|ease|fewer|enough|stop|overdone|clear|clean|get out|scoop|roll off|trim|filter out)\\b";
constexpr auto moreRe = L"\\b(more|add|some|bit|touch|hint|tad|give|want|needs?|could use|like|love|extra|bigger|heavier|drench|soak|wash|put|with|turn up|raise|boost|increase|crank|up|dash|splash|little|slight|slightly|subtle|nice|long|huge|big|across|apply|slap|throw|bring)\\b";

String plainly (const String& q)
{
    auto t = q.replace (String (juce::CharPointer_UTF8 ("\xe2\x80\x99")), "'").toLowerCase();
    static const std::vector<std::pair<const wchar_t*, const wchar_t*>> words {
        { L"\\bdon'?t\\b", L"do not" }, { L"\\bdoesn'?t\\b", L"does not" }, { L"\\bcan'?t\\b|\\bcannot\\b", L"can not" }, { L"\\bisn'?t\\b", L"is not" }, { L"\\baren'?t\\b", L"are not" }, { L"\\bwon'?t\\b", L"will not" }, { L"\\bcouldn'?t\\b", L"could not" }, { L"\\bwasn'?t\\b", L"was not" }, { L"\\bain'?t\\b", L"is not" },
        { L"\\bdidn'?t\\b", L"did not" }, { L"\\bhaven'?t\\b", L"have not" }, { L"\\b(wheres|where's)\\b", L"where is" }, { L"\\b(whats|what's)\\b", L"what is" }, { L"\\b(thats|that's)\\b", L"that is" }, { L"\\bhow's\\b", L"how is" }, { L"\\bthere'?s\\b", L"there is" }, { L"\\btheres\\b", L"there is" }, { L"\\btheyre\\b|\\bthey're\\b", L"they are" },
        { L"\\bit'?s\\b(?= (?!own|sound|notes|volume|tail))", L"it is" }, { L"\\beverythings\\b|\\beverything's\\b", L"everything is" }, { L"\\bi'?m\\b", L"i am" }, { L"\\bi'?ve\\b", L"i have" }, { L"\\b(wanna)\\b", L"want to" }, { L"\\b(gonna)\\b", L"going to" }, { L"\\b(gotta)\\b", L"have to" }, { L"\\bkinda\\b", L"kind of" }, { L"\\bgimme\\b", L"give me" },
        { L"\\blemme\\b", L"let me" }, { L"\\blet em\\b|\\blet 'em\\b", L"let them" }, { L"\\b'?em\\b", L"them" }, { L"\\bu\\b", L"you" }, { L"\\bidk\\b", L"i do not know" }, { L"\\bthru\\b", L"through" }, { L"\\bnvm\\b", L"never mind" }, { L"\\bcuz\\b|\\bcause\\b|\\bbc\\b|\\bcoz\\b", L"because" }, { L"\\bsumn\\b|\\bsmth\\b", L"something" }, { L"\\btho\\b", L"though" },
        { L"\\b(lol|lmao|tbh|ngl|bro|bruh|fr|pls|plz|please|honestly|literally|basically|actually|imo|haha|dude|man|asap|rn|kindly)\\b *", L"" }, { L"([,;.!?]) ?so (?=(?:take|make|turn|cut|bring|slow|speed|give|put|let|move|remove|drop|pull|push|add|raise|lower|could|can|please|the|maybe)\\b)", L"$1 " }, { L"^[ ,]+", L"" }, { L" +(?=,)", L"" }, { L"\\bnothing but\\b", L"only" }, { L"\\b(i|we)(?: would|\'d) (?:really )?(?:like|love)\\b", L"$1 want" }, { L"\\bverb\\b", L"reverb" }, { L"\\bvol\\b", L"volume" }, { L"\\bbass-?lines?\\b", L"bass line" }, { L"\\bhi-?hats?\\b", L"hats" }, { L"\\bmelo\\b", L"melody" }, { L"\\bw/o\\b", L"without" }, { L"\\bw/ ?", L"with " },
        { L"\\bone (?=bars?\\b)", L"1 " }, { L"\\btwo\\b", L"2" }, { L"\\bthree\\b", L"3" }, { L"\\bfour\\b", L"4" }, { L"\\bfive\\b", L"5" }, { L"\\bsix\\b", L"6" }, { L"\\bseven\\b", L"7" }, { L"\\beight\\b", L"8" }, { L"\\bnine\\b", L"9" }, { L"\\bsixteen\\b", L"16" }, { L"\\btwelve\\b", L"12" },
        { L"\\bn(?=ot loud)", L"n" }, { L"\\s+", L" " },
    };
    for (auto& [a, b] : words)
        t = replaced (t, a, b);
    // "ninety four", "a hundred and twenty"
    static const std::vector<std::pair<const wchar_t*, int>> tens { { L"twenty", 20 }, { L"thirty", 30 }, { L"forty", 40 }, { L"fifty", 50 }, { L"sixty", 60 }, { L"seventy", 70 }, { L"eighty", 80 }, { L"ninety", 90 } };
    for (auto& [w, n] : tens)
        for (int guard = 0; guard < 4; ++guard)
        {
            const auto m = match (t, (std::wstring (L"\\b") + w + L"(?:[- ]([1-9]))?\\b").c_str());
            if (m.isEmpty())
                break;
            t = t.replace (m[0], String (n + m[1].getIntValue()));
        }
    if (const auto m = match (t, L"\\b(?:a|1|one) hundred(?: and)? (\\d{1,2})\\b"); ! m.isEmpty())
        t = t.replace (m[0], String (100 + m[1].getIntValue()));
    t = replaced (t, L"\\b(a|1|one) hundred\\b", L"100");
    return t.trim();
}

String lastWords (const StringArray& w, int from) { return w.joinIntoString (" ", from); }

// who is meant nearest to a place in the sentence: just before it, or just after
Targets nearestBefore (const String& text, const juce::var& S)
{
    const auto w = StringArray::fromTokens (text.replaceCharacters (",;:.!?\"", "       ").trim(), " ", "");
    for (int k = w.size(); --k >= 0;)
    {
        auto tg = targetsIn (lastWords (w, k), S);
        if (! tg.any())
            continue;
        // "open hat", "all the drums", "the kick and the clap"
        for (int more = k - 1; more >= std::max (0, k - 4); --more)
        {
            static const StringArray joins { "and", "&", "the", "my", "all", "of", "open", "closed", "whole", "entire", "bass", "every", "kick", "snare", "clap", "hats", "lead", "pad", "drums", "both" };
            if (! joins.contains (w[more]) && ! w[more].containsOnly (""))
                break;
            if (const auto wider = targetsIn (lastWords (w, more), S); wider.any())
                tg = wider;
        }
        return tg;
    }
    return {};
}
Targets nearestAfter (const String& text, const juce::var& S)
{
    // (what it is compared with, or the reason, is somebody else)
    const auto w = StringArray::fromTokens (replaced (text, L"\\b(so (that )?(?!much|many|loud)|because|since|when|while|as soon as|than|compared|instead of|before|after|until|to (match|make|let|give|leave)|under(neath)?|behind|below|above|in the same|as the|that way|like (in|on)|doubling|for the)\\b.*", L"").replaceCharacters (",;:.!?\"", "       ").trim(), " ", "");
    for (int k = 1; k <= w.size(); ++k)
    {
        auto tg = targetsIn (w.joinIntoString (" ", 0, k), S);
        if (! tg.any())
            continue;
        for (int more = k + 1; more <= std::min (w.size(), k + 4); ++more)
        {
            static const StringArray joins { "and", "&", "the", "my", "hat", "hats", "drum", "drums", "line", "kick", "snare", "clap", "lead", "pad", "bass", "chords", "melody", "but", "except", "of", "it" };
            if (! joins.contains (w[more - 1]))
                break;
            if (const auto wider = targetsIn (w.joinIntoString (" ", 0, more), S); wider.any())
                tg = wider;
        }
        return tg;
    }
    return {};
}

bool pitched (const juce::var& c)
{
    const auto role = roleOf (catOf (c));
    return role == "bass" || role == "chords" || role == "lead";
}

// a wish about sound, wherever it stands in the sentence
struct Wish
{
    const wchar_t* re;
    const char* what;   // what it's about: only one wish for each
    const char* say;    // "{}" is who
    bool complaint;     // what is wrong, rather than what to do: a wish for the same thing comes first
};
const std::vector<Wish>& wishes()
{
    static const std::vector<Wish> w {
        // --- out and in
        { L"\\b(everything|everyone|every(?:body| \\w+)|all|nothing|anything|no 1|the others?)(?: else)?,? (?:but|except(?: for)?|apart from|besides|other than)\\b", "solo", "solo {}", false },
        { L"\\b(hear|listen to|play|have)\\b.*\\b(only|alone|isolated|soloed|by (?:itself|themselves)|on (?:its|their) own)\\b|\\bnothing else\\b|\\b(focus|concentrate) on (only|just)\\b", "solo", "solo {}", false },
        { L"\\b(stay (?:silent|quiet|muted|off)|(?:be|keep) silent|switch(?:ed)? (?:it |them |the \\w+ )?off|turn (?:it |them )off|shut (?:\\w+ ){0,4}?up|pretend (?:there is|we have|there was) no|(take|leave|cut|drop|pull|keep) (?:\\w+ ){0,4}?(?:out|off|away)? ?(?:for (?:now|a|the moment|1)|temporarily|while i)|(?:kick|clap|snare|hats?|bass|pad|chords|lead|melody|drums) (?:completely |all )?off\\b(?! (?:beat|the|grid|key|time|to))|go(?:es)? (?:completely )?(?:silent|quiet for)|hush (?:up|completely))\\b", "mute", "mute {}", false },
        { L"\\b(only|exclusively) (?:\\w+ ){0,3}?(hear|play|listen to)\\b|\\bhear (only|nothing but)\\b|\\bon (its|their) own\\b|\\bisolated?\\b|\\bby (itself|themselves)\\b|\\bmute everything (but|except)\\b|\\bnothing but\\b", "solo", "solo {}", false },
        { L"\\bdo not need\\b.*\\b(any ?more|longer|out|gone)\\b|\\bget rid of\\b|\\btake (?:it|them|the \\w+|that \\w+) out\\b|\\b(throw|toss|chuck) (?:it |them |the \\w+ )?(out|away)\\b|\\b(no longer|not) (need|necessary|needed)\\b|\\b(ditch|scrap|delete|bin|trash (?:it|the|that|this|my))\\b(?! (?:the |some |its )?(?:reverb|echo|delay|distortion|swing|steps|notes|hits))|\\b(erase|remove|delete|wipe|cut|take|gone) (?:\\w+ ){0,4}?(entirely|completely|for good|forever|from the project|altogether)\\b|\\bhas to go\\b(?! up| down| a| to)|\\bcan go\\b(?! up| down| a| to)|\\bdoes not belong\\b|\\b(better|fine|cleaner) without\\b|\\bdo not (?:really )?need the\\b|\\bmake .* disappear\\b", "delete", "delete {}", false },
        { L"\\bfrom (zero|scratch)\\b|\\bstart (over|again|fresh) (with|on)\\b|\\bwipe\\b|\\bclean slate\\b|\\bblank\\b|\\berase (?:all |everything|what)\\b|\\bempty (?:out )?the\\b|\\bclear (?:out |away )?(?:the |all |what |every)(?!low|mud|bottom|bass out)", "clear", "clear {}", false },
        { L"\\b((?:^|and |to )silence|mute|shut (?:off|up)|switch off|turn off)\\b(?!.*\\b(reverb|echo|delay|swing|metronome|click|loop|distortion)\\b)", "mute", "mute {}", false },
        { L"\\b(unmute|bring back|switch .* back on|let .* back in)\\b", "mute", "unmute {}", false },
        // --- pitch
        { L"\\b(up|raise|lift|higher|climb(s|ed)?|rise|jump(s|ed)?)\\b.*\\boctaves?\\b|\\boctaves? (up|higher|above)\\b|\\boctaves? too (low|deep)\\b", "pitch", "move {} up an octave", false },
        { L"\\b(down|lower|drop|deeper)\\b.*\\boctaves?\\b|\\boctaves? (down|lower|below|deeper)\\b|\\boctaves? too high\\b", "pitch", "move {} down an octave", false },
        { L"\\btoo (high ?pitched|squeaky|chipmunk)|\\blower (the )?(pitch|tuning)\\b|\\b(tune|pitch|transpose) (?:it |them |the \\w+(?: hats?)? )?(down|lower)\\b|\\blower.pitched\\b", "pitch", "tune {} down 3 semitones", false },
        { L"\\btoo (low ?pitched)\\b|\\b(raise|higher) (the )?(pitch|tuning)\\b|\\b(tune|pitch|transpose) (?:it |them |the \\w+(?: hats?)? )?(up|higher)\\b|\\bhigher.pitched\\b", "pitch", "tune {} up 3 semitones", false },
        // --- where
        { L"\\b(?:to|on|toward|towards|more|bit|little|lil|slightly|hard|fully|far|over|way|halfway|go|goes|lean(?:s|ing)?|move|sits?|somewhat|pan(?:ned)?|push|shift|nudge|scoot|slide|put|tad|touch)(?: \\w+){0,3}? (?:the |my |your )?(left|right)\\b(?!,? ?(?:before|after|away|now|there|here|where|when|from|at|in|then|amount|key|notes?|kind|one))", "pan", "pan {} @side", false },
        { L"\\b(narrower|(?:so|very|really) (?:wide|broad)|too broad|narrow (?:it |them |the \\w+ )?(?:down|in|a bit|a little)|narrow(?= and)|more mono|too wide|less (stereo|wide|width)|(in|to) the (centre|center|middle)|cent(?:er|re) (?:it|them|the \\w+)|mono)\\b(?! stays| free| clear| open)", "width", "make {} narrower", false },
        { L"\\b(left|right) (?:one|side|ear|speaker|channel)\\b|\\bthe (left|right)$", "pan", "pan {} @side", false },
        { L"\\b(squish(?:ed|y)?|squashed|cramped|boxed in|crammed|(?:1|one|a) (?:tiny |single |little )(?:dot|spot|point|place)|surround|all around (?:me|you|us)|both (?:ears|sides|speakers)|stretch (?:it |them |the \\w+ )?(?:out|wide)|(?:to|towards?) the edges|(?:side|ear) to (?:side|ear)|spread (?:it |them |the \\w+ )?(?:out|around|apart|wide|across))\\b", "width", "make {} wider", false },
        { L"\\b(wider|widen|spread (?:it |them |the \\w+ )?(?:out|wide|across)?|more (stereo|width|wide)|too (narrow|mono)|stereo (field|image|spread|width))\\b|\\b(fill|surround|wrap)\\b.*\\b(sides|speakers|headphones)\\b", "width", "make {} wider", false },
        // --- space
        { L"\\b(too|so|really|very|completely|totally|bone|kind of|a bit|pretty|sounds?|is|are|feels?) dry\\b", "reverb", "more reverb on {}", true },
        { L"\\b(?:make|should|want|let|could|put|push|place|like (?:it|they)|sound(?:ing)?)\\b.*\\b(far away|distant|further away|miles away|in the distance)\\b", "reverb", "more reverb on {}", false },
        { L"\\b(far away|distant|miles away|in the distance|(?:drown(?:s|ing)?|swim(?:s|ming)?|lost|buried) in (?:its |their |all )?(?:the |that |own )*(?:reverb|space|echo|wash)|swimming|swimmy|pull (?:it |them |the \\w+ )?closer|bring (?:it |them |the \\w+ )?closer|come closer|nearer)\\b", "reverb", "less reverb on {}", false },
        { L"\\b(church|cathedral|hall|cave|room (?:sound|tone|feel)|float(?:s|ing|y)?|dream(?:y|ier|like)|in (?:outer )?space|ethereal|airport|warehouse|chapel|bathroom|stairwell|garage(?= )|arena|stadium|canyon|tunnel|ballroom|big room|huge room|large room)\\b", "reverb", "@space", false },
        { L"\\b(more |some )?(space|room|air|ambience|atmosphere|depth) around\\b|\\b(?:(?:bit|touch|hint|splash) of|some|a little) (?:room|space|ambience)\\b(?! (?:for|between|to|in))|\\b(roomier|spacious|spacier|wetter|ambient|more distant|far(ther|ther)? away|from a distance|washed out)\\b", "reverb", "more reverb on {}", false },
        { L"\\btoo (wet|washy|roomy|distant|far away|echoey|swimmy)\\b|\\b(drier|dryer|dry (?:it|them|this|that|everything|the \\w+)(?: up| out)?|dry and|dry up|closer(?! together| to)|intimate)\\b|\\bdrowning in (reverb|space)\\b", "reverb", "remove the reverb from {}", false },
        { L"\\b(reverb|reverberation)\\b", "reverb", "@reverb", false },
        { L"\\b(echo(es|ing|ey)?|delay|repeats? (fading|trailing|behind|after)|trail(ing|s)? (off|behind)|repeat(s|ing)? (itself|themselves|back|after)|answer(s|ing)? (itself|back)|yodel\\w*|mountains?|canyon|slap.?back|bounc(e|ing) (off|around|back))\\b", "delay", "@delay", false },
        // --- tone
        { L"\\b(saturat(ed|ion|e)|distort(ed|ion)?|overdrive|drive|dirty|dirtier|grit(ty|tier)?|crunch(y|ier)?|fuzz(y|ier)?|growl(s|ing|ier|y)?|grime|grimy|tape (warmth|sound)|rough(er)? (up|edge)|bite|aggressive|nastier|filthy|filthier|rough (?:it |them |the \\w+ )?up|broken (?:radio|speaker)|blown.?out|angr(y|ier)|mean(?:er)?(?= )|dirt|cassette|worn.?out|rust(y|ier)|burn(t|ing)|fried|lo-?fi crunch)\\b", "drive", "@drive", false },
        { L"\\b(swamp(y)?|soup(y)?|less (?:\\w+ )?(?:bass.?y|boomy|boom|bass)(?! notes)|bloated|rumbl(e|ing|y)|mudd?(y|ying|ies|iness)?|boomy|boom(ing|s)|woolly|low.?end (mess|build.?up)|too (bassy|boomy|bass.?heavy)|(?:too|so) much (bass|low ?end|lows|bottom|sub))\\b|\\b(clear|cut|take|remove|roll|scoop|clean|filter|less|fewer|reduce|trim|get|lose|drop|tame|carve)\\b(?: \\w+){0,4}? (lows|low ?end|low frequencies|bottom end|bottom|bass frequencies)\\b", "low", "less low end on {}", false },
        { L"\\b(no|zero|without|lost|lacks?|lacking|not (?:much|enough|any)|missing)(?: any| all| its| the| real)* (weight|bottom|low ?end|lows|body|sub|depth|bass)\\b|\\b(needs?|wants?|more|add|give|could use|some|extra|boost|with)\\b(?: \\w+){0,3}? (weight|bottom|low ?end|lows|body|sub(?!tl)|depth|girth|warmth|thickness)\\b|\\b(thicker|fatter|fuller|beefier|heavier|meatier|weightier|boomier|bassier|speakers? (?:\\w+ ){0,3}?(?:shak(?:e|ing)|rattl(?:e|ing))|(?:shake|rattle) (?:the|my|your) \\w+|rumble in|deeper(?! (?:pitch|into|note))|warmer low)\\b|\\b(thin|weedy|weightless|anemic|skinny|hollow)\\b(?!.* out\\b)", "low", "more low end on {}", false },
        { L"\\bmuffle\\b|\\b(make|making|want|should|to sound|filter)\\b.*\\b(under ?water|behind a (wall|door)|(another|the next) room|through a wall)\\b", "bright", "make {} darker", false },
        { L"\\b(dull|muffled|blanket(?= over| on)|cardboard|closet|(?:grey|gray) (?:sheet|veil)|veil over|tin can|wax|cotton|inside (?:a|an) (?:\\w+ )?box|ears? (?:are|is) (?:full|blocked|plugged)|lifeless|cloudy|foggy|murky|closed in|boxy|too dark|not bright|underwater|pillow|muted sounding|distant and dark)\\b(?!.*\\bthud\\b)", "bright", "make {} brighter", true },
        { L"\\b(brighter|brighten|bright(?=ness| up)|crisp(er|ness|y)?|sparkl(e|y|ier|ing)|shin(e|ier|y)|glitter(y|ing)?|polish(ed)?|glassy|bite and air|airier|sizzle|shimmer|clearer|(?:more|some|a bit of|a little|a hint of) (?:treble|highs|top ?end|presence|clarity|definition|air(?! around)|sparkle|daylight|light)|open (?:it |them |the \\w+ )?up|glisten|cleaner top|make out (?:which|what) (?:note|word)|no teeth)\\b", "bright", "make {} brighter", false },
        { L"\\b(harsh|piercing|shrill|tinny|(?:too|so|really|very) (?:bright|sharp|trebly|crisp|sizzly|pointy|spiky)|stab(s|bing)?|needles?|pok(?:es|ing) my|ear.?piercing|hurt(s|ing)?(?: my| your| the)? ears|ice.?pick|sibilant|scratchy|grating|painful|abrasive|metallic)\\b", "bright", "make {} darker", true },
        { L"\\b(muffle|darker|darken|duller|warm(?= blanket| and| sound| not|er)|cozy|cosy|velvety?|smooth(er)?(?! out the| transition)|soften(?= the (chords|pad|sound|tone))|mellower|mellow(?= out| down)|warmer|warm (?:it |them |the \\w+ )?up|less (bright|sharp|harsh|treble|highs|top ?end|sizzle)|like (?:it is|they are|it was|they were|it's|theyre|it|they|being)? ?(?:under ?water|behind a (?:wall|door)|in (?:another|the next) room)|soften the (top|highs|edge)|take the edge off|roll off the (top|highs)|low.?pass)\\b", "bright", "make {} darker", false },
        { L"\\b(no|lacks?|lacking|without|not enough|missing|lost its|needs?|more|add|give|want|some|extra)\\b(?: \\w+){0,3}? (punch|transients?|snap|impact|attack|knock|smack|slap|kick to it|oomph|thump|crack|bite to it)\\b|\\b(punchier|punchy|snappier|snappy|harder(?! (?:kick|snare|clap|hat|bass|sound))|hit(s|ting)? (hard|harder)|smack(s|ier)?|knock(s|ing)|flabby|limp|wimpy|flat|weak|soft thud|dull thud|thud|slam|smack|pillows?|cotton balls|(?:hit|hits|punch|kick|slap|feel it|feel)(?: \\w+){0,2} in the (?:chest|face|gut|stomach)|want it to (snap|crack|knock|punch|hit))\\b(?!.*\\b(back in)\\b)", "punch", "make {} punchier", false },
        // --- length
        { L"\\b((?:rings|ringing) (?:on|out)?(?: for)?(?: so| too| way too| that)? ?(long|much)|rings (on|out)|too long|lingers|smears?|drags? on|hangs? (on|around)|never stops?|(long|endless) tail|bleeds? into|overlaps? (?:into |with )?the next|runs? into the next)\\b(?!.*\\b(let|should|too short)\\b)", "length", "make {} shorter", true },
        { L"\\b(chop (?:it|them)|(?:chop|cut|trim|clip) (?:\\w+ )?(?:tail|end)s?|clip (?:it|them|the \\w+)(?: notes?)?|into the next(?: one)?|(?:a )?gap (?:in )?between|not (?:so )?long|little plucks|short (?:and|little|stabs)|goes on (?:forever|and on)|forever|shorter|shorten|tighter|tighten|tight(?= and| \\w+ tail)|choke|clip the tail|cut the tail|trim the tail|snub|staccato|stubby|less (tail|sustain|release|decay))\\b(?!.*\\b(song|pattern|loop|track|intro|outro)\\b)", "length", "make {} shorter", false },
        { L"\\b(cuts? off|too short|stops? (too )?(early|soon|abruptly|dead)|chopped off|dies? (too )?(fast|quickly|early|out)|ends? too (soon|early)|choppy|abrupt)\\b(?!.*\\b(song|track)\\b)", "length", "make {} longer", true },
        { L"\\b(let (?:it |them |the \\w+ |the \\w+ hats? |this |those )(?:ring|breathe out|sustain|fade)|linger|hold (?:each|every|the|those) (?:note|chord)s?|holds? on(?: to)?|lengthen|ring out|ring (?:out )?longer|longer (tail|release|decay|sustain|notes)|more (sustain|release|decay|tail)|sustain(ed)? (?:more|longer)|hold (?:it |them |the \\w+ )?longer|lengthen|draw out|legato)\\b", "length", "make {} longer", false },
        // --- how busy
        { L"\\b(too often|so often|so many|stutters?|only (?:now and then|sometimes|occasionally|every now)|(?:keeps?|keep) changing|(?:chang(?:e|es|ing)|mov(?:e|es|ing)) too much|too (busy|many|crowded|cluttered|full|frantic|much going on|complicated)|doing too much|machine ?gun|non.?stop|all over the place|relentless|cluttered|overplay(s|ing|ed)?|crowded|frantic|hectic|spam(my|ming)?)\\b", "busy", "@fewer", true },
        { L"\\b(only a (?:few|handful)|a handful of|basic notes|bare.?bones|leave out some|leave some out|(?:only|just) the (?:basics|essentials|most important)|thin(?:ned)? (?:it |them |the \\w+(?: hats?)? |that |this )?out|sparser|sparse|simplif(y|ied)|simpler|strip(?:ped)? (?:it |them |the \\w+(?: hats?)? )?(?:down|back)|fewer (?:\\w+ )?(hits|notes|steps|kicks|snares|claps|hats|of)|less (busy|hits|notes|going on)|more minimal|let .* breathe|leave (?:more |some )?(space|gaps|room)|half as many|room to breathe|play less)\\b", "busy", "@fewer", false },
        { L"\\b((?:extra|additional|surprising|some more) (?:\\w+ )?(?:hits?|notes?|kicks?|snares?|claps?|hats?|steps?)|play more|(?:so|too|really|feels?) (?:empty|bare)|(?:awkward |big |empty )gaps|jump(?:s|ing)? (?:around )?more|walk(?:s|ing)? around|super fast|rapid.?fire|(?:tiki|tick|tik|ts){3,}\\w*|keep (?:me|it) moving|fill in the gaps|something (?:in|between) the gaps)\\b", "busy", "@more", false },
        { L"\\b(busier|more (?:\\w+ )?(hits|notes|steps|active|going on|movement|kicks|snares|claps|hats|complex(ity)?|intricate)|twice as many|double the|fill (?:it |them |the \\w+ )?(out|up|in)|(?:quick|fast|rapid|rolling) (?:\\w+[- ])*?(runs|notes|hits|rolls)|too (empty|sparse|bare|simple|plain|basic)|more often|play more|denser)\\b", "busy", "@more", false },
        // --- how loud: last, as so many words can mean it
        { L"\\b(slaps? me|drill(s|ing)? (?:into|through)|(?:my|a) (?:skull|headache)|annoy(s|ing)|(?:more|be) (?:\\w+ )?(?:polite|discreet|modest|subtle|unobtrusive)|get(s|ting)? on my nerves|hog(s|ging)?|sh+h+|(?:way |right |always )?in (?:my|your) face|too strong|tak(?:es?|ing) up (?:all|too|so)|bull(?:y|ies|ying)|shout(s|ing)?|scream(s|ing)?|yell(s|ing)?|louder than everything|drown(s|ing)?(?: out)?(?: the| my| everything| all)|overpower(s|ing)?|dominat(es|ing|e)|cover(s|ing)? (?:up )?(?:the|everything)|too (loud|upfront|prominent|forward|hot|strong)|way louder|(?:much |a lot |far )?louder than(?! (?:it|before|now|that|this))|tak(e|es|ing) over|in your face|blast(s|ing)?|blar(es|ing)|deafening|eat(s|ing) (?:up )?(?:the|everything)|swallow(s|ing)|stick(s|ing) out|sits? on top of|overwhelm(s|ing)?|obnoxious|poking out)\\b", "level", "turn {} down", true },
        { L"\\b(strain(ing)? to|under everything|buried|whisper(s|ing)?|where did .* go|(?:not|can not) hear (?:\\w+ ){0,3}?(?:good|well|enough|properly)|can (?:barely|hardly|not(?: really| even)?) (?:hear|make out|notice)|(?:barely|hardly) (?:hear|audible|there|notice(?:able)?|notice)|inaudible|too (quiet|soft|low|timid|shy|weak|faint|far back)|so (quiet|faint|low|timid)|(?:really|very|pretty|quite|rather) quiet|ought to (?:win|lead)|(?:should|needs to|has to|must) (?:win|lead|stand out|be in charge|be the star)|center stage|spotlight|not (?:\\w+ )?loud enough|get(s|ting)? (lost|buried|drowned|swallowed|covered|masked)|(?:is|are|was|being|been|totally|completely) (lost|buried|drowned|swallowed|hidden|masked)|disappear(s|ing|ed)?|hard to hear|vanish(es|ing)?|hiding|hides?|in the background too|quieter than|struggl(es|ing) to|need(s)? volume|lacks? volume|do(es)? not cut through|timid|shy)\\b", "level", "turn {} up", true },
        { L"\\b(calm (?:\\w+ ){0,6}?down|ease (?:it |them |the \\w+ )?off|take (?:a bit|some|a little|a touch) (?:away |off )?(?:from|off)|drop slightly|hush|quiet (?:the|down|it|them)|quieten|soften|down (?:a|by a) (?:hair|bit|little|notch|touch|tad|smidge|hint|lot|few)|sit (?:way |far |a bit |much )?back|way back|quieter|softer|half (?:the |its )?(?:loudness|volume|level)|turn(?:ed)? (?:\\w+ ){0,4}?down|lower (?:the |its |their )?(level|volume)|lower|bring (?:\\w+ ){0,4}?down|pull (?:\\w+ ){0,4}?(back|down)|come down|go down|tuck(ed)?|back off|ease off|push (?:\\w+ ){0,3}?(back|to the back)|sit (?:further |lower |more )?(?:back|lower|behind|underneath)|less (volume|loud|present|prominent)|in the background|knock (?:\\w+ ){0,3}?down|dial (?:\\w+ ){0,3}?(back|down)|reduce|tame|gentler|calmer level|notch down|take (?:\\w+ ){0,3}?down)\\b", "level", "turn {} down", false },
        { L"\\b((?:up|forward|forwards) (?:a|by a) (?:hair|bit|little|notch|touch|tad|smidge|hint|lot|few)|forward|step (?:up|out)|make (?:\\w+ ){1,3}stronger|louder|turn(?:ed)? (?:\\w+ ){0,4}?up|raise|boost|bring (?:\\w+ ){0,4}?(up|forward|out)|push (?:\\w+ ){0,3}?(up|forward)|come (up|through|forward)|go up|stand out|cut through|more (volume|present|prominent|upfront|level|presence in)|crank|bump|up front|upfront|notch up|be heard|hear more of|pump up|higher in the mix|stronger|poke through|give .* more room)\\b", "level", "turn {} up", false },
    };
    return w;
}

String howMuch (const String& t)
{
    if (has (t, L"\\b(tiny|slightly|a (little|bit|touch|tad|hint|smidge|hair|notch)|subtl[ey]|some ?what|little bit|gently|not too)\\b"))
        return " a little";
    if (has (t, L"\\b(way (more|less|louder|quieter|too)|a lot|lots|much (more|louder|quieter|less)|really|massive(ly)?|huge|super|far too|tons?|drench|heavily)\\b"))
        return " a lot";
    return {};
}

double percent (const String& t)
{
    const auto m = match (t, L"\\b(\\d{1,3}) ?(?:%|percent|per ?cent)");
    if (! m.isEmpty())
        return m[1].getDoubleValue();
    return has (t, L"\\bhalf (the |its |of its )?(volume|level|loudness|as loud)\\b|\\b(at|to|by) half\\b(?! (speed|time|tempo|the (speed|tempo)))") ? 50 : -1;
}

double usualSpeed (const String& t)
{
    static const std::vector<std::pair<const wchar_t*, double>> speeds { { L"\\b(drum ?(and|&|n|'n'?) ?bass|dnb|jungle|liquid)\\b", 174 }, { L"\\bamapiano\\b", 112 }, { L"\\b(jersey)\\b", 140 }, { L"\\b(uk ?garage|garage|2.?step|ukg)\\b", 132 }, { L"\\bdeep house\\b", 122 }, { L"\\btech house\\b", 126 }, { L"\\bhouse\\b", 124 },
                                                                        { L"\\btechno\\b", 130 }, { L"\\btrance\\b", 138 }, { L"\\btrap\\b", 140 }, { L"\\bdrill\\b", 142 }, { L"\\bphonk\\b", 130 }, { L"\\b(boom ?bap|hip.?hop|rap)\\b", 90 }, { L"\\blo-?fi\\b", 80 }, { L"\\b(r ?&? ?n? ?b|rnb|soul)\\b", 72 },
                                                                        { L"\\b(reggaeton|dembow)\\b", 95 }, { L"\\bafro ?(beats?)?\\b", 104 }, { L"\\bdubstep\\b", 140 }, { L"\\bdisco\\b", 118 }, { L"\\bfunk\\b", 104 }, { L"\\b(synthwave|retrowave)\\b", 100 }, { L"\\bhyper ?pop\\b", 160 }, { L"\\breggae\\b", 76 }, { L"\\bmetal\\b", 160 }, { L"\\brock\\b", 124 }, { L"\\bpop\\b", 112 } };
    for (auto& [re, v] : speeds)
        if (has (t, re))
            return v;
    return 0;
}

String keyIn (const String& t)
{
    // ("from A minor down to F# minor": where it goes)
    auto m = match (t, L"\\b(?:to|into)(?: the key of)? ([a-g])( sharp| flat|#|b)? ?(minor|major|min|maj)\\b");
    if (m.isEmpty())
        m = match (t, L"\\b([a-g])( sharp| flat|#|b)? ?(minor|major|min|maj)\\b");
    if (m.isEmpty())
        return {};
    return m[1].toUpperCase() + (m[2] == " sharp" || m[2] == "#" ? "#" : m[2] == " flat" || m[2] == "b" ? "b" : "") + (m[3].startsWith ("mi") ? " minor" : " major");
}

int songBars (const juce::var& S)
{
    double end = 0;
    if (const auto* clips = js::get (S, "clips").getArray())
        for (auto& k : *clips)
            end = std::max (end, js::toNumber (js::get (k, "s")) + model::clipLen (S, k));
    return static_cast<int> (std::ceil (end / 16));
}

// the channel has no notes and no steps in the pattern
bool silent (const juce::var& c, const juce::var& pat)
{
    const auto cell = js::get (js::get (pat, "data"), idOf (c));
    const auto* notes = js::get (cell, "notes").getArray();
    const auto* steps = js::get (cell, "steps").getArray();
    return (notes == nullptr || notes->isEmpty()) && (steps == nullptr || std::none_of (steps->begin(), steps->end(), [] (auto& v) { return js::toNumber (v) > 0; }));
}

bool playsBetween (const juce::var& S, const Targets& who, double from, double to)
{
    if (const auto* clips = js::get (S, "clips").getArray())
        for (auto& k : *clips)
            if (const double s = js::toNumber (js::get (k, "s")); s < to && s + model::clipLen (S, k) > from && ! js::truthy (js::get (k, "a")))
                if (const auto pat = model::findPat (S, js::get (k, "p")); js::truthy (pat))
                    for (auto& c : who.list)
                        if (! silent (c, pat))
                            return true;
    return false;
}

// --- the song: who plays from where to where
Meaning songMeaning (const String& sentence, const juce::var& S)
{
    // ("why wait until halfway? The melody should be there from the first bar")
    const auto t = replaced (replaced (sentence, L"^why [^?]*\\? *(?=\\w)", L""), L"\\b(from|at|in) the (very )?(first|opening) bar\\b", L"$1 the start");
    Meaning m;
    const int end = songBars (S);
    const auto who = targetsIn (replaced (replaced (t, L"\\b(and |then )+(everything|it all|all of it|the rest)\\b.*", L" "), L"\\b(whole |entire |full |this |the |my )*(song|track|arrangement|thing|mix)\\b", L" "), S);
    const auto leaveOut = [&] (const Targets& tg, int from, int to, const String& when)
    {
        juce::Array<juce::var> ids;
        for (auto& c : tg.list)
            ids.add (idOf (c));
        m.direct.actions.add (js::obj ({ { "do", "leaveOut" }, { "channels", ids }, { "from", from }, { "to", to } }));
        m.direct.actions.add (js::obj ({ { "do", "mode" }, { "value", "song" } }));
        m.direct.actions.add (js::obj ({ { "do", "open" }, { "window", "list" } }));
        const auto n = tg.names();
        if (! playsBetween (S, tg, (from - 1) * 16, (to - 1) * 16))
        {
            m.direct.actions.clear();
            m.direct.say = n.substring (0, 1).toUpperCase() + n.substring (1) + (tg.drums || tg.list.size() > 1 ? " don't" : " doesn't") + " play there in the song already, so nothing needs to change. The playlist (F5) shows who plays when.";
            return;
        }
        m.direct.say = n.substring (0, 1).toUpperCase() + n.substring (1) + (tg.drums || tg.list.size() > 1 ? " stay" : " stays") + " out of the song " + when + " now. Press Space to hear it, or say \"undo\".";
    };
    const bool song = has (t, L"\\b(song|track|arrangement|playlist|timeline|intro|outro|verse|chorus|bridge|drop|break ?down|build.?up|section|bars?)\\b");
    // two sections or more by name: laid out in that order
    {
        StringArray names;
        const std::wstring w (t.toWideCharPointer());
        const auto& re = compiled (L"\\b(intro|verse|pre.?chorus|chorus|hook|bridge|break ?down|drop|outro)\\b");
        for (auto it = std::wsregex_iterator (w.begin(), w.end(), re); it != std::wsregex_iterator(); ++it)
            names.add (String (it->str().c_str()));
        if (names.size() >= 3 || (names.size() == 2 && has (t, L"\\b(then|followed by|into)\\b|,")))
            if (! has (t, L"\\b(chords?|melod(y|ies)|bass ?lines?|louder|quieter|reverb|between|before|after|in the|during)\\b"))
            {
                for (auto& n : names)
                    m.commands.add ("add " + String (n == "intro" || n == "outro" ? "an " : "a ") + (n == "hook" ? String ("chorus") : n));
                return m;
            }
    }
    const auto barsFor = match (t, L"\\b(?:for|first|opening|initial)(?: the)?(?: first)? (\\d+) bars?\\b");
    const auto from = match (t, L"\\b(?:from|at|on|until|till|before|after|not until|in(?:to)?) (?:the )?(?:bar |measure )(\\d+)\\b|\\bafter (\\d+) bars?\\b");
    // "one after another, first the bass, then the drums, finally the chords"
    if (end >= 4 && has (t, L"\\b(first|start(s|ing)?|begin(s|ning)?|open(s|ing)?)\\b.*\\b(then|after that|next|later|finally|followed by)\\b") && has (t, L"\\b(1 after (another|the other)|one after (another|the other)|one by one|1 by 1|join(s|ing)?|come(s)? in|enter(s)?|arrive(s)?|finally)\\b") && ! has (t, L"\\b(pattern|loop|notes?|hits?|steps?|alone)\\b"))
    {
        std::vector<Targets> order;
        StringArray seen;
        for (auto& c : StringArray::fromLines (replaced (t, L"\\s*(?:[;.!?]+(?=\\s|$)|,|\\bthen\\b|\\bafter that\\b|\\bfinally\\b|\\bnext\\b|\\bfollowed by\\b)\\s*", L"\n")))
            if (auto tg = nearestAfter (c, S); ! tg.list.empty() && ! tg.all && ! seen.contains (tg.names()))
            {
                seen.add (tg.names());
                order.push_back (tg);
            }
        if (order.size() >= 2)
        {
            const int step = std::clamp (end / static_cast<int> (order.size()), 1, 4);
            String when;
            for (size_t i = 1; i < order.size(); ++i)
            {
                if (! playsBetween (S, order[i], 0, step * static_cast<int> (i) * 16))
                {
                    when << (i + 1 == order.size() && i > 1 ? " and " : i > 1 ? ", " : "") << order[i].names() << " where it already did";
                    continue;
                }
                juce::Array<juce::var> ids;
                for (auto& c : order[i].list)
                    ids.add (idOf (c));
                const int bar = 1 + step * static_cast<int> (i);
                m.direct.actions.add (js::obj ({ { "do", "leaveOut" }, { "channels", ids }, { "from", 1 }, { "to", bar } }));
                when << (i + 1 == order.size() && i > 1 ? " and " : i > 1 ? ", " : "") << order[i].names() << " from bar " << bar;
            }
            m.direct.actions.add (js::obj ({ { "do", "mode" }, { "value", "song" } }));
            m.direct.actions.add (js::obj ({ { "do", "open" }, { "window", "list" } }));
            m.direct.say = "They come in one after another now: " + order[0].names() + " first, then " + when + ". Press Space to hear it, or say \"undo\".";
            return m;
        }
    }
    // "chords alone for 4 bars, and then the drums"
    if (has (t, L"\\b(start|starts|opens?(?= with)|begin|begins|opening|beginning|intro|kick off|kicks off|first)\\b") && has (t, L"\\b(alone|only|just|nothing but|solo|on (its|their) own|by (itself|themselves))\\b") && ! has (t, L"\\b(pattern|loop|notes?|hits?|steps?|beats? \\d)\\b"))
    {
        const auto tg = nearestBefore (t.upToFirstOccurrenceOf (" alone", false, false).upToFirstOccurrenceOf (" on its own", false, false).upToFirstOccurrenceOf (" by itself", false, false).upToFirstOccurrenceOf (" on their own", false, false), S);
        const auto after = nearestAfter (replaced (match (t, L"\\b(?:only|just|nothing but) (?!then|after)(.*)$")[1], L"\\b(then|before|until|and then)\\b.*", L""), S);
        const auto& u = after.any() && ! has (t, L"\\b(alone|on (its|their) own|by (itself|themselves))\\b") ? after : tg;
        if (! u.list.empty() && ! u.all)
        {
            StringArray n;
            for (auto& c : u.list)
                n.add (nameOf (c));
            m.commands.add ("add an intro with just the " + (u.drums ? String ("drums") : n.joinIntoString (" and the ")) + " for " + (barsFor.isEmpty() ? String ("4") : barsFor[1]) + " bars");
            return m;
        }
    }
    if (end >= 2 && ! who.list.empty() && ! who.all && who.list.size() < 7)
    {
        const bool out = has (t, L"\\b(hold|keep|leave|stay|take|pull|drop|remove|silence|silent|quiet|without|no|mute|cut|out|wait|save|not play|stop|disappear|gone|absent|only (?:from|come|comes|start|starts|enter|enters|join|joins))\\b");
        const bool in = has (t, L"\\b(come|comes|coming|enter|enters|start|starts|join|joins|kick in|kicks in|arrive|arrives|begin|begins|bring|brought|only from|from bar|show up|appear|appears|play)\\b");
        if (has (t, L"\\b(before|right before|just before|until) the (very )?(end|last|final)\\b|\\bnear the end\\b") && out)
        {
            const auto n = match (t, L"\\b(\\d+) bars?\\b");
            const int len = std::clamp (n.isEmpty() ? 1 : n[1].getIntValue(), 1, std::max (1, end - 1)), last = has (t, L"\\b(back in|return|comes? back|slams?|then everything)\\b") ? end : end + 1;
            leaveOut (targetsIn (has (t, L"\\bdrums?\\b") ? String ("the drums") : t, S), std::max (1, last - len), last, "for " + String (len) + (len > 1 ? " bars" : " bar") + " near the end");
            return m;
        }
        if (out && has (t, L"\\bfirst half\\b|\\b(until|till) (the )?(middle|half ?way|second half)\\b|\\bhalf ?way (through|in)\\b"))
        {
            leaveOut (nearestBefore (t, S).any() && has (t, L"^(hold|keep|leave|save)") ? nearestAfter (t, S) : who, 1, end / 2 + 1, "for the first half");
            return m;
        }
        if (out && has (t, L"\\b(second|last|other) half\\b"))
        {
            leaveOut (who, end / 2 + 1, end + 1, "in the second half");
            return m;
        }
        if (const auto range = match (t, L"\\bbars? (\\d+) ?(?:to|-|until|till|through|and) ?(?:bar )?(\\d+)\\b"); ! range.isEmpty() && out && ! in && has (t, L"\\b(song|playlist|arrangement|track)\\b"))
        {
            leaveOut (who, range[1].getIntValue(), range[2].getIntValue() + 1, "in bars " + range[1] + " to " + range[2]);
            return m;
        }
        if (! from.isEmpty() && (in || out) && (song || has (t, L"\\bstay out\\b")) && ! has (t, L"\\b(pattern|loop|note|notes|step|steps)\\b"))
            if (const int bar = from[1].isNotEmpty() ? from[1].getIntValue() : from[2].getIntValue() + 1; bar > 1 && bar <= end && has (t, L"\\b(song|only|until|till|before|wait|out|after)\\b"))
            {
                // ("keep the bass out of the song until": the song isn't who)
                const auto nearest = nearestBefore (replaced (t.upToFirstOccurrenceOf (from[0], false, false), L"\\b(out )?of the (song|track|arrangement|playlist)\\b", L" "), S);
                leaveOut (nearest.any() ? nearest : who, 1, bar, "until bar " + String (bar));
                return m;
            }
        // "take the hats out of the intro": its first bars (a song has no named parts, but it does have a start and an end)
        if (const auto part = match (t, L"\\b(?:in|from|during|of|for|off|until after|till after) (?:the |my )?(intro|beginning|start|outro|ending)\\b"); ! part.isEmpty() && end >= 4
            && has (t, L"\\b(out|no|without|remove|delete|mute|silence|drop|cut|lose|leave out|keep .* out|don'?t (?:want|need|play)|not play|stay out|skip|wait)\\b") && ! has (t, L"\\b(add|make|write|create|an) (an? )?(\\w+ )?(intro|outro)\\b"))
        {
            const int bars = std::min (4, end / 2);
            if (has (part[1], L"outro|ending"))
                leaveOut (who, end - bars + 1, end + 1, "for the last " + String (bars) + " bars");
            else
                leaveOut (who, 1, bars + 1, "for the first " + String (bars) + " bars");
            return m;
        }
        // "no chords in the opening bars"
        if (has (t, L"\\b(no|without|leave out|skip|hold back)\\b.*\\b(opening|first few|first couple of|early) bars\\b"))
        {
            leaveOut (who, 1, 3, "for the first 2 bars");
            return m;
        }
        // "take the drums out at bar 9"
        if (! from.isEmpty() && out && ! in && has (t, L"\\b(at|from|after) (the )?(bar |measure )?\\d") && ! has (t, L"\\b(pattern|loop|note|notes|step|steps|for|until|till|to)\\b"))
            if (const int bar = from[1].isNotEmpty() ? from[1].getIntValue() + (has (t, L"\\bafter bar\\b") ? 1 : 0) : from[2].getIntValue() + 1; bar > 1)
            {
                if (bar > end)
                    m.direct.say = "The song is " + String (end) + " bars long, so nothing plays at bar " + String (bar) + " yet. Say \"repeat the song\" to make it longer.";
                else
                    leaveOut (who, bar, end + 1, "from bar " + String (bar));
                return m;
            }
        if (! barsFor.isEmpty() && out && has (t, L"\\bfirst \\d+ bars\\b"))
        {
            leaveOut (who, 1, barsFor[1].getIntValue() + 1, "for the first " + barsFor[1] + " bars");
            return m;
        }
    }
    // "cut the last two bars", "make the song sixteen bars long"
    if (const auto n = match (t, L"\\b(?:cut|remove|delete|drop|lose|trim|chop|take)\\b.*\\blast (\\d+ )?bars?\\b"); ! n.isEmpty() && who.list.empty() && has (t, L"\\b(song|track|arrangement|ending|end)\\b") && end > 1)
    {
        const int bars = std::clamp (n[1].trim().isEmpty() ? 1 : n[1].getIntValue(), 1, end - 1);
        leaveOut (targetsIn ("everything", S), end - bars + 1, end + 1, "for its last " + String (bars) + (bars > 1 ? " bars" : " bar"));
        m.direct.say = "Cut the last " + String (bars) + (bars > 1 ? " bars" : " bar") + ": the song is " + String (end - bars) + " bars long now. Say \"undo\" to have it back.";
        return m;
    }
    if (const auto n = match (t, L"\\b(?:song|track|arrangement)\\b.*\\b(?:to|be|is|of|last|for|at least) (\\d{1,3})\\b(?: bars?)?(?! ?(?:bpm|beats|%))"); ! n.isEmpty() && has (t, L"\\bbars?\\b") && has (t, L"\\b(stretch|long|longer|extend|last|length|make|repeat|continue)\\b") && n[1].getIntValue() > end && end > 0)
    {
        m.direct.actions.add (js::obj ({ { "do", "repeatSong" }, { "bars", n[1].getIntValue() } }));
        m.direct.actions.add (js::obj ({ { "do", "mode" }, { "value", "song" } }));
        m.direct.actions.add (js::obj ({ { "do", "open" }, { "window", "list" } }));
        m.direct.say = "The song is " + n[1] + " bars long now: what was there repeats. Change it up with \"add a breakdown\" or \"hold the melody back until bar " + String (end + 1) + "\".";
        return m;
    }
    // "can the lead come in right from the start"
    if (who.list.size() == 1 && has (t, L"\\b(come|comes|coming|start|starts|enter|enters|join|joins|be there|play|plays|kick|kicks|begin|begins|in|there)\\b.*\\b(from|at|in) the (very )?(start|beginning|top|first bar|very first bar|opening bar)\\b|\\b(come|comes|start|starts|enter|enters|join|joins|begin|arrive)( \\w+)? (sooner|earlier)\\b") && ! has (t, L"\\b(loop|pattern|bar|step|notes?|hits?)\\b"))
    {
        m.commands.add ("bring the " + nameOf (who.list.front()) + " in at bar 1");
        return m;
    }
    if (has (t, L"\\b(beat|music|everything|song|drums|it all)\\b.*\\b(stops?|pauses?|cuts? out|drops? out|goes (quiet|silent)|disappears?|breathes?)\\b.*\\b(back|again|return|slams?|before)\\b|\\b(a|some) (moment|part|bit|section|place) (where|to breathe|without drums|of (quiet|calm))\\b") && ! has (t, L"\\b(\\d bars?|playback|space ?bar)\\b"))
    {
        m.commands.add ("add a breakdown");
        return m;
    }
    if (who.any() && ! who.master && ! who.all && ! has (t, L"\\b(song|track|arrangement|outro|intro|drop|ending)\\b"))
        return m;
    if (has (t, L"\\b(drop)\\b") && has (t, L"\\b(a|an|the|big|huge|proper|where|need|want|be) (\\w+ )?drop\\b"))
        m.commands.add ("add a drop");
    else if (has (t, L"\\boutro\\b|\\b(a|an|no|proper|needs?|real|nice|good) ending\\b|\\bends? (too |so )?(abruptly|suddenly)\\b|\\b(wind|wrap) (it )?(down|up)\\b|\\bproper end\\b"))
        m.commands.add ("add an outro");
    else if (has (t, L"\\b(where is|no|needs?|want|missing|give|like|could use|deserves?|have)\\b.*\\b(intro|bridge|break ?down|build.?up|verse|chorus)\\b"))
        m.commands.add ("add " + String (has (t, L"\\bintro\\b") ? "an " : "a ") + match (t, L"\\b(intro|bridge|break ?down|build.?up|verse|chorus)\\b")[1]);
    else if (has (t, L"\\b(repeat|again|1 more time|one more time|once more|second time|twice|loop)\\b") && has (t, L"\\b(whole|entire|all|song|track|everything)\\b") && has (t, L"\\b(bars|song|track|arrangement|everything|thing)\\b") && ! has (t, L"\\b(repetitive|repeats too)\\b"))
        m.commands.add ("repeat the song");
    else if (has (t, L"\\b(song|track|it|this)\\b.*\\b(too (short|quick|fast over)|over (way |far |much )?(too )?(quick|quickly|soon|fast)|ends? (way |far |much )?too (soon|quick|quickly|early)|not long enough|(ends?|over|finished|stops) before (i|you|we|it)\\b|(should|needs to|must|has to) be longer)\\b|\\b(full|whole|complete|proper|real|finished|entire) (song|track|arrangement)\\b(?= (out of|from)\\b)|\\b(turn|make|want|need|build)\\b.{0,16}\\b(an?|into a) (full|whole|complete|proper|real|finished|entire) (song|track|arrangement)\\b|\\b(turn|make|build|expand|develop)\\b.*\\binto (a|an) (\\w+ )?(song|track|arrangement)\\b")
             && ! has (t, L"\\b(louder|quieter|speed|tempo|faster|slower)\\b"))
        m.commands.add ("arrange it into a song");
    else if (has (t, L"\\b(repetitive|monotonous|same (thing |loop )?(all|the whole|over and over|again and again|from start)|never changes|nothing (ever )?(changes|happens)|(goes|stays|sounds) the same|no variation|gets (old|boring)|needs? (more )?variation|no structure)\\b"))
        m.commands.add ("arrange it into a song");
    return m;
}

// the speed, the swing or the mood of all of it
String feelOf (const String& t, bool drums)
{
    const bool little = has (t, L"\\b(bit|little|slightly|touch|tad|hair)\\b");
    if (has (t, L"\\b(less|too much|no|remove|without|swings? too much|stop) ?(the )?(swing(ing)?|shuffle|bounce)?\\b") && has (t, L"\\b(swing(s|ing)?|shuffle|bounce)\\b") && ! has (t, L"\\bno swing yet|has no swing|there is no\\b"))
        return has (t, L"\\b(less|bit)\\b") ? "less swing" : "no swing";
    if (has (t, L"\\bstraight(er|en)?\\b") && has (t, L"\\b(want|make|play|keep|should|beat|grid|timing|it)\\b") && ! has (t, L"\\b(too|so) straight\\b"))
        return "no swing";
    if (has (t, L"\\b(robotic|robot|stiff|mechanical|rigid|(too )?(perfect|quantized|on the grid|straight)|(lean|laid|sit|sits|drag|play)s? (?:a (?:bit|little) )?(back|behind)|behind the beat|bouncier|bouncy|more (bounce|swing|groove|swagger|human|shuffle|funk|sway)|(some|bit of|little) (swing|bounce|shuffle|groove|sway)|shuffled?|swung|swing (it|a|more)|off.?(the )?grid|looser|stumbl(?:e|es|ing)|lands? (?:exactly|precisely)|stroll|hands in its pockets|mpc|dilla|feels? human|groovier|funkier|sway|like a (machine|computer|metronome))\\b"))
        return "more swing";
    if (has (t, L"\\bhalf (as fast|the speed|speed|the tempo|time)\\b|\\b(tempo|speed|bpm)\\b.*\\bin half\\b|\\bhalve the (tempo|speed)\\b"))
        return "half the tempo";
    if (has (t, L"\\b(twice as fast|double (the )?(speed|tempo|time))\\b"))
        return "double the tempo";
    if (has (t, L"\\b(drag(ging|s)?(?! (?:the|and|it))|sluggish|too slow|so slow|sleepy|lethargic|plodding|crawl(s|ing)?|pick up the pace|speed (it|this|things|everything)( all)? up|faster|quicker|hurry|more (pace|speed)|needs? speed|(bump|crank|turn|push|raise|put|bring|up) (up )?the (speed|tempo|bpm)( up)?(?! down)|up ?tempo|like a snail|syrup|treacle|(hair|bit|little|tad|touch) slow(?!er)|walking pace|jog(ging)?)\\b") && ! has (t, L"\\b(should|want|make)\\b.*\\b(sleepy|crawl|snail)\\b"))
        return little ? "a bit faster" : "faster";
    if (has (t, L"\\b(too fast|so fast|rush(ing|ed|es)?|frantic|hectic|slow (it|this|things|everything)(( all)? down)?|racing|slow down|slower|less rushed|(runs?|running) (ahead|away)|can not keep up|out of breath|chasing|walking slowly|crawl|slow motion)\\b"))
        return little ? "a bit slower" : "slower";
    if (! drums && has (t, L"\\b(chill(er|ed)?( out)?|relax(ed|ing)?|calm(er)?|mellow(er)?|laid.?back|easy ?going|sooth(e|ing)|gentle|gentler|sleepier|peaceful|less (intense|aggressive|energetic|hype)|study|late.?night|lullaby|rain(y|ing)?|coffee|campfire|sunset|lazy|bed.?time|fall asleep to|nothing (jumpy|loud|crazy))\\b"))
        return "make it more relaxed";
    if (has (t, L"\\b(hits?|smacks?|knocks?|punch(es)?|slaps?|slams?) (\\w+ )?harder\\b"))
        return "make the drums punchier";
    if (! drums && has (t, L"\\b(more (energy|energetic|hype|excit(ing|ement)|intense|intensity|powerful|power|drive|epic|life)|(gym|party|club|festival|stadium) energy|hyped?|lacks? energy|low energy|no energy|needs? energy|needs? (some )?life|gym|work.?out|party|dance floor|harder|go(es)? harder|bang(s|er)?|lit|turn (it |this )?up a notch|bigger|wake (it|this|me|people|everyone) up|(i am|puts?|putting|makes?|making)( \\w+)? (falling asleep|fall asleep|sleepy|to sleep)|lifeless|exciting|adrenaline|pumped)\\b") && has (t, L"\\b(want|need|needs|like|could|should|make|give|more|get|has|have|is|am|feels?|let|put|lacks?|be)\\b"))
        return "make it more energetic";
    if (! drums && has (t, L"\\b(happier|happy|cheer(ful)?( \\w+)? up|cheerful|joyful|uplifting|funeral|too (sad|depressing|gloomy|dark and sad)|less (sad|gloomy|depressing))\\b") && ! has (t, L"\\btoo (happy|cheerful|joyful)\\b"))
        return "change the chords to something happy";
    if (! drums && has (t, L"\\b(too (happy|cheerful|joyful|cheesy)|sadder|melanchol(y|ic)|heartbroken|make (me|people|you|them) cry|tear.?jerker)\\b"))
        return "change the chords to something sad";
    return {};
}

// a word for a channel that means only it: "Short Punchy Kick" would ask for a short punchy one
String callIt (const juce::var& c, const juce::var& S)
{
    for (auto* word : { "kick", "snare", "clap", "closed hat", "open hat", "bass", "pad", "chords", "lead", "melody" })
        if (const auto tg = targetsIn (word, S); tg.list.size() == 1 && idOf (tg.list.front()) == idOf (c))
            return nameOf (c).equalsIgnoreCase (word) ? nameOf (c) : String (word);
    return nameOf (c);
}

// what is wished for the sounds there are; "it" is the first one, until another is named
StringArray soundWishes (const String& core, const juce::var& S, const juce::var& first)
{
    StringArray out;
    // "bass at 70 percent, clap at 50"
    const bool percents = has (core, L"\\d ?(%|percent|per cent)|\\bvolume\\b");
    if (percents && ! has (core, L"\\b(reverb|delay|echo|drive|distortion|width|swing|pan)\\b"))
    {
        StringArray rest;
        juce::var about;
        for (auto& c : StringArray::fromLines (replaced (core, L"\\s*(?:[;.!?]+(?=\\s|$)|,|\\band\\b|\\bbut\\b)\\s*", L"\n")))
        {
            const auto n = match (c, L"\\b(?:at|to|like|around|about|of) (?:like |about |around )*(\\d{1,3})\\b(?! ?(?:bpm|bars?|steps?))");
            const auto tg = nearestAfter (c, S);
            if (! n.isEmpty() && n[1].getIntValue() <= 100 && ! tg.list.empty() && ! tg.all && ! tg.drums)
            {
                about = tg.list.front();
                for (auto& x : tg.list)
                    out.add ("set the volume of the " + callIt (x, S) + " to " + n[1] + "%");
            }
            else
                rest.add (c);
        }
        if (! out.isEmpty())
        {
            // "and nudge it to the right"
            out.addArray (soundWishes (rest.joinIntoString (", "), S, about));
            return out;
        }
    }
    StringArray clauses = StringArray::fromLines (replaced (core, L"\\s*(?:[;.!?]+(?=\\s|$)|,|\\bbut\\b|\\band then\\b|\\bthen\\b)\\s*", L"\n"));
    clauses.trim();
    clauses.removeEmptyStrings();
    // "less reverb and more echo" is two, "the kick and the clap" one
    for (int i = 0; i < clauses.size(); ++i)
        if (const int at = clauses[i].indexOf (" and "); at > 0)
        {
            const auto a = clauses[i].substring (0, at), b = clauses[i].substring (at + 5);
            const auto speaks = [] (const String& x) { return std::any_of (wishes().begin(), wishes().end(), [&x] (auto& w) { return has (x, w.re); }); };
            // ("too crunchy and fuzzy" is one)
            if (speaks (a) && speaks (b) && ! (StringArray::fromTokens (b.trim(), " ", "").size() < 3 && has (a, L"\\b(too|so|less|not|no|more)\\b") && ! has (b, L"\\b(too|so|less|more|not|no)\\b")))
            {
                clauses.set (i, a);
                clauses.insert (i + 1, b);
            }
        }
    struct Found
    {
        const Wish* wish;
        Targets who;
        String clause;
        int at;
        bool flip;
    };
    std::vector<Found> found;
    Targets last;
    if (js::truthy (first))
        last.list.push_back (first);
    for (int i = 0; i < clauses.size(); ++i)
    {
        const auto& c = clauses[i];
        const std::wstring w (c.toWideCharPointer());
        StringArray kinds;
        Targets here;
        std::vector<Found> mine;
        for (auto& wish : wishes())
        {
            std::wsmatch m;
            if (i > 0 && ! found.empty() && c.startsWith ("like "))
                break;
            if (String (wish.what) == "pan" && has (c, L"\\b(left and right|left to right|right and left)\\b"))
                continue;
            if (kinds.contains ("solo") || kinds.contains ("mute") || kinds.contains ("delete") || kinds.contains (wish.what) || ! std::regex_search (w, m, compiled (wish.re)))
                continue;
            // (a level only when nothing else explains the words: "bring up the reverb", "turn down the lows")
            if (String (wish.what) == "level" && ! kinds.isEmpty() && ! kinds.contains ("mute") && ! has (c, L"\\b(volume|level|louder|quieter)\\b"))
                continue;
            if (juce::StringArray { "solo", "delete", "clear" }.contains (wish.what) && ! mine.empty())
                continue;
            kinds.add (wish.what);
            const String before (w.substr (0, static_cast<size_t> (m.position (0))).c_str()), inside (m.str (0).c_str()), after (w.substr (static_cast<size_t> (m.position (0) + m.length (0))).c_str());
            auto tg = nearestBefore (before, S);
            if (String (wish.what) == "solo" && inside.contains ("except"))
                tg = nearestAfter (inside + after, S);
            // ("take the snare out and put a clap there" is nothing to do with the clap when there's no snare)
            if (! tg.any() && targetsIn (before + inside, S).missing.isNotEmpty())
                continue;
            // ("more punch in the kick", "turn the kick up", "the bass is drowning out the lead": it's the bass)
            if (! tg.any() || (has (before, L"\\b(make|making|makes|let|give|turn|put|pull|bring)\\b") && ! tg.any()))
                if (const auto in = nearestAfter (replaced (inside, L"\\blow ?end\\b|\\b(much|less|no|more|extra|some|enough|any) (bass|sub)\\b", L" "), S); in.any())
                    tg = in;
            if (! tg.any() && last.any() && has (before + inside, L"\\b(it|them|they)\\b"))
                tg = last;
            if (! tg.any())
                tg = nearestAfter (after, S);
            if (tg.any())
                here = tg;
            mine.push_back ({ &wish, tg, c, i, ! wish.complaint && has (before, L"\\b(less|not (so|as|that|too)|no more|too|way too|too much|stop being so|a lot less)( of)?( the| that)? *$") });
        }
        for (auto& f : mine)
            if (! f.who.any())
                f.who = here.any() ? here : nearestBefore (c, S);
        // "and the clap deserves the same"
        if (mine.empty() && ! found.empty() && has (c, L"\\b(same|too|as well|likewise)\\b"))
            if (const auto tg = nearestAfter (c, S); tg.any())
                mine.push_back ({ found.back().wish, tg, found.back().clause, i, found.back().flip });
        // nobody named: who was talked about just before
        for (auto& f : mine)
            if (! f.who.any())
                f.who = last;
        if (const auto named2 = here.any() ? here : nearestAfter (c, S); named2.any())
            last = named2;
        else if (! mine.empty() && mine.front().who.any())
            last = mine.front().who;
        found.insert (found.end(), mine.begin(), mine.end());
    }
    // (someone named only later: "way too loud, that kick")
    for (auto& f : found)
        if (! f.who.any())
            f.who = has (f.clause, L"\\b(everything|anything|anywhere|whole|all of (it|them)|all (the )?(sounds|channels|instruments)|the (mix|song|track))\\b") ? targetsIn ("everything", S) : targetsIn (core, S);
    const auto ids = [] (const Targets& tg)
    {
        StringArray s;
        for (auto& c : tg.list)
            s.add (idOf (c));
        return s.joinIntoString (",");
    };
    // a complaint gives way to a wish about the same one, unless both say the same
    std::vector<Found> kept;
    for (auto& f : found)
    {
        // ("it sounds like it's in a bathroom" says what is wrong as well)
        const auto describes = [] (const Found& x) { return x.wish->complaint || has (x.clause, L"^(?:and |it |they |this |that )*(?:sounds?|feels?|seems?) (?:like|as if)\\b"); };
        const bool answered = describes (f) && std::any_of (found.begin(), found.end(), [&] (auto& o) { return ! describes (o) && (o.at != f.at || String (o.wish->what) != f.wish->what) && (ids (o.who) == ids (f.who) || (String (o.wish->what) == f.wish->what && String (f.wish->what) != "busy")); })
                           // ("take the chords out, I want to check the melody by itself")
                           || (String (f.wish->what) == "solo" && std::any_of (found.begin(), found.end(), [&] (auto& o) { return o.at < f.at && String (o.wish->what) == "mute"; }));
        // (said twice: the last word counts, "it was fun, but take the dirt out")
        const auto twice = std::find_if (kept.begin(), kept.end(), [&] (auto& o) { return String (o.wish->what) == f.wish->what && ids (o.who) == ids (f.who); });
        if (answered)
            continue;
        if (twice != kept.end())
            *twice = f;
        else
            kept.push_back (f);
    }
    for (auto& f : kept)
    {
        const auto& c = f.clause;
        if (! f.who.any() && kept.size() < 3 && String (f.wish->what) == "low")
        {
            out.add (String (f.wish->say).startsWith ("more") != f.flip ? "more low end on the bass" : "clean the low end");
            continue;
        }
        if (! f.who.any() && ! f.who.master)
            continue;
        // ("the hats" are the open ones too, for how they sound)
        if (String (f.wish->what) != "busy" && has (core, L"\\bhats\\b") && ! has (core, L"\\b(closed|open) ?hats?\\b") && ! f.who.all && ! f.who.drums && std::any_of (f.who.list.begin(), f.who.list.end(), [] (auto& x) { return catOf (x) == "Hats"; }))
            if (const auto* chans = js::get (S, "channels").getArray())
                for (auto& x : *chans)
                    if (catOf (x) == "Open Hats" && std::none_of (f.who.list.begin(), f.who.list.end(), [&x] (auto& y) { return idOf (x) == idOf (y); }))
                        f.who.list.push_back (x);
        String say (f.wish->say);
        if (say == "@space")
            say = has (c, L"\\b(too (much|many|big)|less|no|not|remove|without|get rid|take (off|out|away)|lose|kill|drowning|stop|enough)\\b") ? "less reverb on {}" : "more reverb on {}";
        // ("less shine" is darker, "too warm" is brighter)
        if (f.flip)
            for (auto& [a, b] : std::initializer_list<std::pair<const char*, const char*>> { { "make {} brighter", "make {} darker" }, { "make {} wider", "make {} narrower" }, { "more low end on {}", "less low end on {}" }, { "make {} longer", "make {} shorter" }, { "turn {} up", "turn {} down" }, { "@more", "@fewer" }, { "more reverb on {}", "less reverb on {}" } })
                if (say == a || say == b)
                {
                    say = say == a ? b : a;
                    break;
                }
        const bool less = has (c, lessRe), more = has (c, moreRe) || has (c, wantRe);
        for (auto& [mark, name] : std::initializer_list<std::pair<const char*, const char*>> { { "@reverb", "reverb" }, { "@delay", "delay" }, { "@drive", "drive" } })
            if (say == mark)
            {
                juce::ignoreUnused (more);
                    say = less ? (has (c, L"\\b(less|reduce|lower|too (much|many|strong|heavy)|dial|ease|back off|tone|turn down)\\b") && ! has (c, L"\\bno\\b") ? "less " + String (name) + " on {}" : "remove the " + String (name) + " from {}") : "more " + String (name) + " on {}";
                if (const double p = percent (c); p >= 0 && say.isNotEmpty())
                    say = "set the " + String (name) + " of {} to " + String (p) + "%";
            }
        if (say.isEmpty())
            continue;
        if (say.contains ("@side"))
        {
            say = "pan {} " + match (c, L"\\b(left|right)\\b")[1];
            if (has (c, L"\\b(hard|fully|all the way|completely)\\b"))
                say = "pan {} hard " + match (c, L"\\b(left|right)\\b")[1];
        }
        const bool level = String (f.wish->what) == "level";
        if (String (f.wish->what) == "solo" && f.who.all && f.who.but.isNotEmpty())
        {
            out.add ("solo " + f.who.but);
            continue;
        }
        if (String (f.wish->what) == "solo" && (f.who.all || f.who.master))
            continue;
        const double p = level ? percent (c) : -1;
        if (p >= 0 && ! has (c, L"\\bby \\d"))
            say = "set the volume of {} to " + String (p) + "%";
        if ((f.who.master || f.who.all) && say.startsWith ("less low end"))
        {
            out.add ("clean the low end");
            continue;
        }
        if (String (f.wish->what) == "delete" && has (c, L"\\b(bars?|notes?|bits?|part of|half|hits?|steps?|beats?|end|ending|start|beginning|intro|outro|verse|chorus|bridge|drop)\\b"))
            continue;
        if (f.who.master || (f.who.all && level && f.who.but.isEmpty()))
        {
            if (level)
                out.add (say.contains ("up") ? "make the whole song louder" : say.contains ("down") ? "make the whole song quieter" : "set the master volume to " + String (p) + "%");
            else if (! StringArray { "solo", "delete", "mute", "clear", "@fewer", "@more" }.contains (f.wish->what))
                out.add (say == "make {} brighter" ? "more treble on everything" : say == "make {} darker" ? "less treble on everything" : say.replace ("{}", "everything"));
            continue;
        }
        const auto much = StringArray { "level", "reverb", "delay", "drive", "pan" }.contains (f.wish->what) && p < 0 && ! f.wish->complaint ? howMuch (c) : String();
        const auto add = [&] (const String& who, bool notes)
        {
            auto s = say;
            if (s == "@fewer" || s == "@more")
                s = String (s == "@fewer" ? "fewer " : "more ") + (notes ? "notes in" : "hits on") + " {}";
            out.addIfNotAlreadyThere (s.replace ("{}", who) + much);
        };
        if (f.who.drums && f.who.but.isEmpty())
            add ("the drums", false);
        else if (f.who.all && f.who.but.isEmpty())
        {
            say = say == "make {} brighter" ? "more treble on {}" : say == "make {} darker" ? "less treble on {}" : say;
            add ("everything", false);
        }
        else if (String (f.wish->what) == "solo")
        {
            StringArray n;
            for (auto& ch : f.who.list)
                n.add ("the " + callIt (ch, S));
            add (n.joinIntoString (" and "), false);
        }
        else
            for (auto& ch : f.who.list)
                add ("the " + callIt (ch, S), pitched (ch));
    }
    return out;
}

// --- wanting to know
const std::vector<std::pair<const wchar_t*, const char*>>& topics()
{
    static const std::vector<std::pair<const wchar_t*, const char*>> v {
        { L"\\b(only|just)\\b.*\\b(hear|plays?|playing)\\b.*\\b(loop|pattern|drums?)\\b.*|\\b(not|instead of) (hear(ing)? |play(ing)? )?the (whole|full|entire) song\\b|\\b(whole|full|entire) song\\b.*\\b(not|does not|will not) play", "The switch next to the Play button says what plays: **Pat** loops the open pattern, **Song** plays everything in the playlist from start to end. Click **Song** (or say \"play the song\") and press Space. If the playlist (F5) is empty, say \"arrange it into a song\" first." },
        { L"\\b(new|another|second|blank|empty) pattern\\b|\\b(make|create|add|start)\\b.*\\bpatterns?\\b", "Press **New** at the top of the channel rack (F6). Clone next to it makes a copy of the open one instead. You can also just tell me: \"new pattern\"." },
        { L"\\bmud(dy|diness)?\\b.*\\b(frequenc|where|range|which|hz)|\\b(frequenc\\w*|where|range|which|hz)\\b.*\\bmud", "Muddy means too much between roughly 200 and 500 Hz, the low mids, where the bass, the chords and the kick's body all pile up. Turn the low band of the EQ down on everything except the kick and bass, in the mixer (F9), or say \"less low end on the pad\"." },
        { L"\\b(silent|no sound|not (?:play|playing|hear|sound(?:ing)?)|nothing plays|break something|broke something)\\b", "A channel only plays where it has notes or steps. In **Song** mode it also needs its pattern in the playlist (F5) at that spot, so staying out of the first bars is normal, and often on purpose. If it's silent everywhere, look for a mute light on it in the channel rack or a solo on another one." },
        { L"\\b(arrange(ment)?|finish)\\b.*\\bmix(ing)?\\b|\\bmix(ing)?\\b.*\\b(arrange(ment)?|finish|first|last)\\b", "Most people do a rough mix as they go (levels only, so nothing fights), finish the arrangement, and only then do the detailed mix: what needs fixing changes when parts come and go." },
        { L"\\b(harsh|hiss|sibilan)", "Harshness sits between roughly 2 and 5 kHz, and hiss above 8 kHz. Turn the high band of the EQ down on what hurts, or tell me: \"make the hats darker\"." },
        { L"\\b(frequenc(y|ies)|hz|hertz|low ?end|mids|highs)\\b", "Roughly: under 60 Hz is sub you feel, 60 to 200 Hz is bass, 200 to 500 Hz is body (and mud), 500 Hz to 2 kHz is where voices and melodies live, 2 to 5 kHz is bite, and above 8 kHz is air. The EQ on each mixer strip (F9) turns lows, mids and highs." },
        { L"\\b(loud(er)?|loudness|quiet)\\b.*\\b(other|pro|professional|spotify|real) (songs?|tracks?|music)\\b|\\bas loud as\\b", "Finished songs are mastered. Say \"master my song\", or press Finish the song on the mixer's Master strip (F9): Beatbench listens to it, sets its tone and brings it to the same loudness, without crackle. Turning everything up only makes it distort." },
        { L"\\bkick\\b.*\\bbass\\b|\\bbass\\b.*\\bkick\\b", "The kick and the bass share the lowest part of the sound, so one hides the other. Let the bass dip when the kick hits (say \"sidechain the bass to the kick\"), or place their notes apart." },
        { L"\\bhow (many|long)\\b.*\\b(bars?|song|intro|verse|chorus)\\b", "Common lengths: intro 4 to 8 bars, verse 16, chorus 8, bridge 8, outro 4 to 8. At 120 BPM, 8 bars take 16 seconds, so 60 to 90 bars make a song of two to three minutes." },
        { L"\\b(which|what)\\b.*\\b(key|scale)\\b", "For something dark or emotional, A, C, D or F minor; for something bright, C, G or D major. Say \"set the key to F minor\" and the piano roll lights up its notes." },
    };
    return v;
}
} // namespace

String withoutNicknames (const String& message, const juce::var& S)
{
    if (has (message.toLowerCase(), L"\\b(rename|call(ed)?|name[ds]?)\\b"))
        return message;
    // (a kind of music or an artist is no nickname: the boom of "boom bap" isn't the kick)
    if (const auto m = musicNamed (message); m && ! m->guessed && message.substring (m->start, m->start + m->length).containsChar (' '))
    {
        const String kept ("zqzq");
        const auto name = message.substring (m->start, m->start + m->length);
        return withoutNicknames (message.substring (0, m->start) + kept + message.substring (m->start + m->length), S).replace (kept, name);
    }
    static const std::vector<std::pair<const wchar_t*, const wchar_t*>> names {
        { L"\\b(the|my|a|main|catchy|that|new|whole|nice) (little |main |whole )?tune\\b", L"$1 melody" },
        { L"\\b(the |that |those |them |my |this )(\\w+ )?(low(er)?|deep|growly|rumbly|bottom)( \\w+)? (notes?|parts?|stuff|things?|line|sounds?|one|bits?)\\b", L"the bass" },
        { L"\\b(keep|make|turn|bring) (the )?low (stuff|notes|part)\\b", L"$1 the bass" },
        { L"\\b(thump(y|ing|er)?|thud(dy|ding)?|boom(y|ing)|pounding|big|low|bass) drums?\\b", L"kick" },
        { L"\\b(thump(y|ing|er)?|thud(dy|ding)?|boom(y|ing)|pounding) (thing|hit|hits|beat|sound|one)\\b", L"kick" },
        { L"\\b(the|that|this|my|a|an extra|extra|a big|every) (thumper|thump|thud|boom)\\b", L"$1 kick" },
        { L"\\b(snappy |sharp |cracky )?(hand.?clap(s|ping)?|hand sounds?|hand thing|clapp(y|ing)( thing| sound| noise)?)\\b", L"clap" },
        { L"\\b(hiss(y|ing)? |long |longer |second |other |splash(y|ing) |sizzl(y|ing) |open |washy |ring(y|ing) ){1,3}(cymbals?|hi.?hats?|high.?hats?)\\b", L"open hat" },
        { L"\\b(little |small |tiny |short |fast |quick |closed |first |ticky |tick(ing)? ){1,2}(cymbals?|metal thing|hi.?hats?)\\b", L"closed hat" },
        { L"\\b(tick(y|ing)?|tss+t?s*|tsk|ts|chh+|sss+|tch|tik)( (tick(y|ing)?|tss+t?s*|tsk|ts|tik))* (things?|noises?|sounds?|ones?|bits?|stuff|parts?)\\b", L"hats" },
        { L"\\b(\\w+.ish |background |held |long |sustained )?(chordy|chords?) (things?|instruments?|sounds?|parts?|bits?|stuff|layer)\\b", L"chords" },
        { L"\\b(background|sustained|held) chords\\b", L"chords" },
        { L"\\b(main |high |top )(tune|line|part|notes?)\\b", L"melody" },
        { L"\\b(the |my |all the )(drumming|percussion|beats? part|drum (hits|sounds|part|kit|stuff))\\b", L"$1drums" },
        { L"\\bdrum (hits?|sounds?|part|stuff|kit)\\b", L"drums" },
        { L"\\b(the|that) closed one\\b", L"the closed hat" },
        { L"\\b(the|that) open one\\b", L"the open hat" },
        { L"\\b(the |my )?drummer\\b", L"the drums" },
        { L",? ?\\b(and |cause |because )?(she|he|you|they)( is|'?s| are|'?re)( probably| kind of)? right\\b", L"" },
        { L"\\bi (get|got|am|feel|keep getting)( \\w+)? (lost|confused|dizzy)\\b", L"" },
        { L"\\b(give me|i want|i need|i'd like|we need) (some |a bit |a lot |much )?more (bass|kick|lead|pad|drums)\\b(?! (line|notes?|hits?|pattern|sounds?|rolls?|fills?|s\\b))", L"turn up the $3" },
        { L"\\beverything (behind|under|underneath|around|over|on top of|next to) (the )?(\\w+)", L"everything except the $3" },
        { L"\\bbass-?y\\b", L"boomy" },
        { L"\\b(\\w{3,}) n (?!b\\b|bass)", L"$1 and " },
        { L"\\b(everything|everyone|all|nothing) (apart from|other than|besides|except for)\\b", L"$1 except" },
        { L"\\b(hear|behind|over|under|not) (the )?drum\\b(?!s| (and|n|&|machine|roll|fill|pattern|beat|kit))", L"$1 the drums" },
    };
    // (a channel with such a name is that one)
    String own (" ");
    if (const auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            own << nameOf (c).toLowerCase() << " ";
    auto t = message;
    for (auto& [re, to] : names)
        if (const auto m = match (t.toLowerCase(), re); ! m.isEmpty() && ! has (m[0], L"\\b(open|closed) hats?\\b") && ! own.contains (m[0].trim().fromFirstOccurrenceOf (" ", false, false).isEmpty() ? m[0] : " " + m[0].fromFirstOccurrenceOf (" ", false, false) + " "))
        {
            const auto low = t.toLowerCase();
            const auto changed = replaced (low, re, to);
            if (changed != low)
                t = changed;
        }
    return t;
}

bool wantsToKnow (const String& message)
{
    const auto t = plainly (message);
    if (has (t, L"^(would you say|do you think|should i|is it (normal|ok|okay|bad|better|true|wrong|possible|because|supposed)|did i|am i|have i)\\b"))
        return true;
    // ("why wait? The melody should be there", "what this needs is a trumpet")
    if (has (t, L"\\? ?\\w[^?]*\\b(should|let us|let's|make|give|please|try|want|need|put|add|turn|that)\\b[^?]*$") && ! has (t, L"\\b(difference|mean|explain|why is)\\b"))
        return false;
    if (! message.containsChar ('?') && has (t, L"^(what|when|where|which) .*\\b(is|are|would be) (a|an|some|the|more|less|mostly|to|that|exactly|how)\\b") && ! has (t, L"^what (is|are|does|do)\\b"))
        return false;
    if (has (t, L"[,.?!;] ?(and )?(can|could|would) (i|we|you)\\b(?! (please )?(explain|tell|describe))"))
        return false;
    if (has (t, L"^(you know|imagine|think of|picture)\\b"))
        return false;
    // ("can you make it louder?", "what if it was slower?", "how about strings?" ask for something)
    const bool asking = has (t, L"^(wait |ok |so |and |but |hey |um |also )*(can|could|would|will|may)( not)? (you|we|i|it|this|that|the|there|my|they)\\b|^(what if|how about|what about|why not|why do not (we|you)|what would it)\\b|\\b(can|could) you\\b(?! (?:please )?(?:explain|tell|describe|show))");
    if (has (t, L"\\bwhat does (that|this|it|\\w+) (even )?mean\\b|\\bwhat is (that|the (actual |real |main )?(difference|point))\\b|\\bwhy is (that|this|it)\\b|\\bwhat is the \\w+ between\\b|\\bhow does (that|it|this) work\\b|\\bi do not (get|understand) (what|how|why)\\b|\\bwhat am i (doing|missing)\\b"))
        return true;
    if (has (t, L"^(is|are|does|do) (my|the|this|it|these|our)\\b"))
        return true;
    if (asking)
        return has (t, L"\\b(explain|tell me|describe)\\b");
    if (has (t, L"^(wait |ok |so |and |but |hey |um |also |quick question,? ?)*(what|why|which|who|when|where|how|is|are|does|do|did|should|am) ") && (message.containsChar ('?') || has (t, L"^(wait |ok |so |and |but |hey )*(what|why|which|how (do|does|can|come|many|much|long|to)) ")))
        return ! has (t, L"^(when(ever)? the|when i)\\b") || message.trimEnd().endsWithChar ('?');
    return message.containsChar ('?') && has (t, L"[.,?!] ?(what|why|which|how|where)\\b[^.?!]*\\?") ? true : message.trimEnd().endsWithChar ('?') && has (t, L"^when people\\b|\\b(which|what|why|how) [^.,]*\\?$") && ! has (t, L"\\b(what if|how about|what about)\\b");
}

bool asksToMake (const String& message)
{
    return has (plainly (message), L"\\b(make|write|create|add|give|generate|compose|build|cook|produce|come up with|start|do|drop|throw|lay|program|whip|want|need|try|let's (hear|have|get)|another|new|something|surprise|type beat|in the style)\\b|^(an? |some )?(\\w+ ){0,4}(beat|groove|drums|chords?|progression|melody|bass ?line|loop|song|pattern|track)\\b.{0,30}$");
}

Meaning meaningOf (const String& message, const juce::var& S)
{
    Meaning out;
    auto t = plainly (message);
    const auto num = StringArray::fromTokens (t, " ", "").size();

    // --- nothing in particular
    if (has (t, L"\\b(wait|no|oops|nah|ugh|never ?mind|hold on)\\b.*\\b(undo|go back|put (it|that) back|revert)\\b|\\b(undo|revert) (that|it|this|the last)\\b|\\bgo back to (how|what|the way) it was\\b|\\bi (liked|preferred) (it|how it was|the old one|the last one) (better )?(before|better|more)\\b|\\bput (it|that|everything) back( (how|the way) it was)?$|\\bthat (was|is) worse\\b|\\bdid not (want|mean|ask for) that\\b|\\bwas better before\\b") && ! has (t, L"\\bhow (do|can) i\\b"))
    {
        out.commands.add ("undo");
        return out;
    }
    if (has (t, L"\\btake (that|it|this)( last)?( \\w+)? back\\b|\\bliked (it|this|that)( \\w+)? (how|the way|as|like) it was\\b|\\bliked it (before|better)\\b|\\b(forget|scratch|cancel|reverse) (that|it|what (i|you) (just )?(said|did)|the last)\\b|\\bnot what i (meant|wanted|asked)\\b|\\bmistake\\b.*\\b(back|undo|before)\\b|\\b(1 step|a step) back\\b|\\bnever happened\\b|\\b(did not|do not) (like|want) (what|whatever) you\\b|\\bwhatever you (just )?(did|changed)\\b"))
    {
        out.commands.add ("undo");
        return out;
    }
    if (has (t, L"\\b(do not know what (to do|comes) (next|now)?|what (do|should|can|could) (i|we) do (next|now)|i am (stuck|lost)|what now|no idea what (to|comes)|out of ideas|run out of ideas|what is (the )?next( step)?)\\b"))
    {
        const int end = songBars (S);
        bool drumsOnly = true;
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                drumsOnly = drumsOnly && ! pitched (c);
        out.direct.say = String ("Here are a few ways to go on:\n\n") + (drumsOnly ? "- Give the drums company: \"write chords\", then \"write a bass line\"\n" : "- Change what bores you first: \"another melody\", \"change the sound of the lead\"\n")
                       + (end < 24 ? "- Turn the loop into a song: \"arrange it into a song\"\n" : "- Make the song breathe: \"add a breakdown\", \"hold the melody back for the first half\"\n")
                       + "- Add one small thing: \"add a shaker\", \"a drum fill at the end\"\n- Get a second opinion on the balance: \"mix it for me\"\n\nOr drop a song you like on this panel, and I'll make something with its feel.";
        return out;
    }
    if (wantsToKnow (message))
    {
        const auto l = t.toLowerCase();
        const auto explained = explanations (l);
        if (has (l, L"\\bdifference\\b|\\bvs\\b|\\bor\\b.*\\b(which|better)\\b") && explained.size() > 1)
            out.direct.say = explained[0] + "\n\n" + explained[1] + (has (l, L"\\breverb\\b") && has (l, L"\\b(delay|echo)\\b") ? "\n\nIn short: delay is separate repeats you can count, reverb is so many at once that they blur into a room." : "");
        else
            for (auto& [re, say] : topics())
                if (out.direct.say.isEmpty() && has (l, re))
                    out.direct.say = String::fromUTF8 (say);
        if (out.direct.say.isEmpty() && explained.size() > 0 && has (l, L"\\b(mean|means|what is|what are|explain|how does .* work)\\b"))
            out.direct.say = explained[0];
        return out;
    }
    if (has (t, L"\\b(press|hit|push|click|tap) (the )?(go|play|start)( button)?\\b|^(ok |now |so )*(start|play|run) (it|this|the (song|beat|music|track|thing)|that|playback)( (please|now|back|again|for me|from the (start|top)))*$|\\b(hear|play|run) (\\w+ ){0,3}from the (top|start|beginning)\\b|\\b(let me|can i|i want to|let us) hear (it|this|that|what (we|i) (have|got))( (now|so far|please))*$"))
    {
        out.commands.add ("play");
        return out;
    }
    if (has (t, L"\\b(without|not) (messing (up|with)|ruining|losing|touching|changing|breaking|destroying|wrecking) (this|the|what|my|it|that|anything)\\b") && has (t, L"\\b(try|experiment|idea|play around|test|copy|different version|version|mess around)\\b"))
    {
        out.commands.add ("copy the pattern");
        return out;
    }
    if (has (t, L"\\b(blank|empty|fresh|clean|new) (1|one|pattern|page|canvas|slate)\\b") && ! has (t, L"\\b(how|bars?|clear|with|melody|bass|chords)\\b"))
    {
        out.commands.add ("new pattern");
        return out;
    }
    if (has (t, L"\\b(keep|leave|let)\\b.*\\b(looping|loop|on repeat|repeating|going round)\\b|\\bon (a )?(loop|repeat)\\b|\\bloop (this|that|it)( (bit|part|section|pattern|bar))?\\b.*\\b(while|as) i\\b") && ! has (t, L"\\b(stop|do not)\\b"))
    {
        out.direct.actions.add (js::obj ({ { "do", "mode" }, { "value", "pat" } }));
        out.direct.actions.add (js::obj ({ { "do", "play" } }));
        out.direct.say = "The open pattern plays round and round now, and you can change it while it does. Space stops it. To loop part of the song instead, drag across the ruler at the top of the playlist (F5).";
        return out;
    }

    // what is left alone, and what is fine, is no wish
    const auto whole = t;
    t = replaced (t, L"[ ,;]*\\b(and |but |so |then )?(do not (touch|change|move|mess with)|(leave|keep) (?!it out|out|some|more|only|just)(\\w+ ){1,4}?(alone|as (it|they) (is|are|was|were)|(exactly )?(where|how|like) (it|they) (is|are)|the same|untouched)|i am happy with|i (really )?like|i love)\\b[^,.;]*", L"").trim();
    // what something is for, compared with or reminds of isn't what is asked
    auto core = replaced (t, L"[ ,]*\\b(that way|so that|in order to|so (?:it|they|there|the \\w+|we|i|you)(?: is| are)?(?= (?:can|do|does|will|stays?|feels?|answers?|sits?|gets?|bounces?|a gap)\\b))\\b.*?(?=[.,;!?]|$)", L"");
    core = replaced (core, L"^(compared (?:with|to)|next to|unlike|on|in|through|with) (?:my |the |all the )?(?:\\w+ )?(\\w+)(?= ?,)", L" ");
    if (core.trim().length() < 6)
        core = t;

    // --- the song's order, and its length
    const bool make = has (t, L"\\b(start me off|(fresh|brand new|all new)\\b.*\\b(idea|beat|track|loop)|(add|write|give me|want|need|create) (some |a |an )?((?!the |my )\\w+ )?(drums|bass|chords|melody|lead)(,| and| with) ((?!the |my )\\w+ ){0,3}(drums|bass|chords|melody|lead))\\b") || has (t, L"\\b(write|compose|generate|make (?:me )?(?:a|an|some)|create|give me (?:a|an|some)|come up with|cook)\\b.*\\b(beat|chords|progression|melody|bass ?line|loop|groove|song|drums)\\b");
    const auto everyone = targetsIn (core, S);

    // --- the key and the tempo
    if (const auto key = keyIn (t); key.isNotEmpty() && ! make && ! has (t, L"\\b(chords?|melody|progression|bass ?line|beat|loop) in\\b|\\bscale mean|\\b(write|compose)\\b"))
        out.commands.add ("change the key to " + key);
    if (! make)
    {
        static const std::wregex re (L"\\b([5-9]\\d|1\\d\\d|2[0-3]\\d)(?:\\.\\d+)?\\b(?! ?(?:%|percent|per cent|bars?|steps?\\b(?! a minute)|notes?|times|hz|db|ms|semi|st\\b|seconds|minutes|hits|years|degrees))");
        std::wsmatch m;
        const std::wstring w (t.toWideCharPointer());
        const bool cue = has (t, L"\\b(bpm|beats (per|a) minute|steps a minute|tempo|speed)\\b");
        if (std::regex_search (w, m, re) && (cue || (everyone.list.empty() && usualSpeed (t) > 0) || has (t, L"\\b(project|song|track|beat|it|everything|this) (?:\\w+ )?(?:to|at) (?:about |around |like )?\\d{2,3}\\b")) && ! has (t, L"\\b(volume|level)\\b"))
            out.commands.add ("tempo " + String (m.str (1).c_str()));
        else if (cue && usualSpeed (t) > 0 && has (t, L"\\b(speed|tempo)\\b"))
            out.commands.add ("tempo " + String (usualSpeed (t)));
    }
    if (! out.commands.isEmpty() && (everyone.list.empty() || everyone.all || everyone.master))
    {
        if (const auto f = feelOf (replaced (t, L"\\b(faster|slower|speed|slow|quicker)\\b", L" "), false); f.contains ("swing"))
            out.commands.add (f);
        else if (const auto g = feelOf (t, false); ! out.commands[0].startsWith ("tempo") && (g.contains ("faster") || g.contains ("slower")))
            out.commands.add (g);
        return out;
    }

    if (! make && out.commands.isEmpty())
        if (auto m = songMeaning (t, S); m.any())
        {
            // "wait until bar three, and when they come in I want them to hit harder"
            if (! m.direct.actions.isEmpty() && ! everyone.list.empty())
                for (auto& c : StringArray::fromLines (replaced (core, L"\\s*(?:[;.!?]+(?=\\s|$)|,)\\s*", L"\n")))
                    if (! has (c, L"\\b(bars?|half|start|end|beginning)\\b"))
                    {
                        m.commands.addArray (soundWishes (c, S, everyone.list.size() == 1 ? everyone.list.front() : juce::var()));
                        if (everyone.drums && feelOf (c, true).contains ("punchier"))
                            m.commands.addIfNotAlreadyThere ("make the drums punchier");
                    }
            return m;
        }

    // --- how long the pattern is
    // "a second version of the beat for the chorus", "a version without the kick, as its own pattern"
    if (has (whole, L"\\b(second|another|different|separate|alternative|new|1 more|a) version\\b") && has (whole, L"\\b(beat|pattern|loop|drums|this|it)\\b") && ! has (whole, L"\\bversion of (the )?(song|app|program)\\b"))
    {
        out.commands.add ("copy the pattern");
        if (const auto without = match (whole, L"\\b(?:without|minus|with no) ([^,.;!?]+)")[1]; without.isNotEmpty())
            for (auto& c : nearestAfter (without, S).list)
                out.commands.add ("clear the " + callIt (c, S));
        return out;
    }
    const bool twice = has (t, L"\\b(double|twice) (?:the |its )?(length|as long)\\b|\\bdouble (?:the |its )length\\b|\\b(go on|be|last|run) twice as long\\b") && ! has (t, L"\\b(song|notes?|tail|reverb)\\b");
    if ((twice || has (t, L"\\bbars?\\b")) && has (t, L"\\b(pattern|beat|loop|melody|run|stretch|extend|instead of|not enough|longer|repeats?|space for)\\b") && ! has (t, L"\\b(song|intro|outro|every|each|silence|drop|alone|last|first|chords?)\\b") && ! make)
    {
        const std::wstring w (t.toWideCharPointer());
        const auto& re = compiled (L"\\b(?:(not|than|of|from|only|is) )?(\\d+)\\b(?! ?(?:%|bpm|beats|steps|notes))");
        int best = 0;
        if (twice)
        {
            auto p = model::curPat (S);
            if (everyone.list.size() == 1 && silent (everyone.list.front(), p))
                if (const auto* pats = js::get (S, "patterns").getArray())
                    for (auto& o : *pats)
                        if (! silent (everyone.list.front(), o))
                        {
                            p = o;
                            break;
                        }
            const int now = static_cast<int> (js::toNumber (js::get (p, "len"))) / 16;
            best = now < 2 ? 2 : 4;
        }
        for (auto it = std::wsregex_iterator (w.begin(), w.end(), re); it != std::wsregex_iterator(); ++it)
            if (const int n = std::stoi (it->str (2)); it->str (1) != L"not" && it->str (1) != L"than" && it->str (1) != L"from" && (n == 1 || n == 2 || n == 4))
                best = std::max (best, n);
        if (best > 0)
        {
            const auto cur = model::curPat (S);
            if (everyone.list.size() == 1 && silent (everyone.list.front(), cur))
                if (const auto* pats = js::get (S, "patterns").getArray())
                    for (auto& p : *pats)
                        if (! silent (everyone.list.front(), p))
                        {
                            const auto name = js::get (p, "name").toString();
                            out.direct.actions.add (js::obj ({ { "do", "patternLength" }, { "pattern", js::get (p, "id") }, { "length", best * 16 } }));
                            out.direct.actions.add (js::obj ({ { "do", "selectPattern" }, { "pattern", js::get (p, "id") } }));
                            out.direct.say = "The pattern " + name + ", where the " + nameOf (everyone.list.front()) + " plays, is " + String (best) + (best > 1 ? " bars" : " bar") + " long now. What was in it repeats: say \"change the ending\" to vary it.";
                            return out;
                        }
            out.commands.add ("make the pattern " + String (best) + (best > 1 ? " bars" : " bar"));
            return out;
        }
    }

    if (has (t, L"\\bfills?\\b(?! (?:in|up|out|the|it|this|that|my))") && has (t, L"\\b(drums?|beat|loop|bar|end)\\b") && ! make)
    {
        out.commands.add ("add a drum fill");
        return out;
    }

    // --- another sound, or another part
    const auto wanted = replaced (core, L"\\b(my|as an?|like an?|like the|like those|of every|for my|the way an?|every|as in|like in)\\b [^,.;?!]*", L" "); // ("as loud as a trumpet" asks for none)
    const auto inst = match (wanted, instrumentRe)[1];
    bool named = false; // the instrument is one the project has
    if (inst.isNotEmpty())
        named = ! targetsIn (inst, S).list.empty();
    const auto others = inst.isEmpty() || named ? everyone : targetsIn (core.replace (inst, " "), S);
    const auto one = [&S] (const String& text, const Targets& of) -> juce::var
    {
        const auto n = nearestAfter (text, S);
        return n.list.size() == 1 ? n.list.front() : of.list.empty() ? juce::var() : of.list.front();
    };
    // ("the snare" that isn't there is no wish for one)
    const bool absent = inst.isNotEmpty() && has (t, (std::wstring (L"\\b(the|my) (\\w+ )?") + inst.toWideCharPointer() + L"\\b").c_str()) && ! has (t, L"\\b(missing|there is no|instead of|to the|into the|with the|over to)\\b");
    const auto partWith = [&core] (const String& what)
    {
        for (auto& c : StringArray::fromLines (replaced (core, L"\\s*(?:[;.!?]+(?=\\s|$)|,)\\s*", L"\n")))
            if (c.contains (what))
                return c;
        return core;
    };
    juce::var onto; // what a new sound was put on, or nothing for a new channel
    bool placed = false;
    if (inst.isNotEmpty() && ! named && ! absent && ! has (partWith (inst), L"\\b(like (?:an? )?\\w+ (?:and|but)|do not (?:want|need|like)|no more|too much)\\b") && ! make)
    {
        const bool swap = has (t, L"\\b(be|were|was|become|becomes|played (?:on|by|with)|play(?:ing)? (?:on|with)|instead|replace|swap|change|switch|turn|better than|carry|sound like|as|into an?|rather|over to)\\b") && ! has (t, L"\\b(would be|could be|be nice|be cool|add|as well|on top of|alongside|along with|together with|underneath|doubling|layer)\\b.*") && ! has (t.upToFirstOccurrenceOf (inst, false, false), L"\\balso\\b");
        const bool swap2 = has (t, L"\\b((play|plays|playing|doing|on|for|carrying|covering|taking) the (melody|chords|bass( line)?|lead|harmony)|change it over|switch it|swap it|replace it|instead of the|take over the|carry)\\b");
        if ((swap || swap2) && ! others.list.empty() && ! others.all && ! others.master)
        {
            onto = one (core.replace (inst, " "), others);
            out.commands.add ("change the " + nameOf (onto) + " to a " + inst);
            placed = true;
        }
        else if (! has (t, L"^(how|where|why)\\b") && (has (t, wantRe) || has (t, L"\\b(there is no|no|missing|without a|would|sick|dope|cool|nice|beautiful|perfect|fits?|here)\\b")) && ! has (t, L"\\b(plucks?|vox)\\b(?=.*\\b(pattern|studio)\\b)"))
        {
            out.commands.add ("add " + String (inst.endsWithChar ('s') && ! inst.endsWith ("brass") ? "" : "a ") + inst);
            placed = true;
        }
    }
    if (placed)
    {
        // what else is asked, in another part of the sentence
        auto parts = StringArray::fromLines (replaced (core, L"\\s*(?:[;.!?]+(?=\\s|$)|,|\\band\\b|\\bbut\\b|\\bthen\\b)\\s*", L"\n"));
        for (int i = parts.size(); --i >= 0;)
            if (parts[i].contains (inst) || parts[i].startsWith ("like "))
                parts.remove (i);
        const auto more = soundWishes (parts.joinIntoString (", "), S, onto);
        if (js::truthy (onto)) // (first, while it still has its name)
            for (int i = more.size(); --i >= 0;)
                out.commands.insert (0, more[i]);
        else
            out.commands.addArray (more);
        return out;
    }
    if (inst.startsWith ("808") && named && has (core.replace (inst, " "), L"\\bbass\\b") && has (t, L"\\b(be|be 1|become|change|turn|swap|switch|make|use|into|instead|replace|like)\\b") && ! has (t, L"\\b(louder|quieter|and)\\b"))
    {
        out.commands.add ("change the bass to an 808");
        return out;
    }
    if (has (t, L"\\b(different notes|other notes|change the notes|notes? (are|is) wrong|play something (else|different)|sounds? off.?key|out of key|what the \\w+( line)? should (?:play|do)|fight(ing)?.*\\bnotes)\\b") && ! has (t, L"\\b(hear|listen|alone|nothing but|only)\\b") && others.list.size() > 0 && ! others.all)
    {
        out.commands.add ("change the " + String (pitched (others.list.front()) ? "notes of the " : "pattern of the ") + nameOf (others.list.front()));
        return out;
    }
    // ("an upright bass would suit this better")
    if (const auto b = match (wanted, L"\\b((?:upright|double|acoustic|electric|slap|slapped|fretless|synth|picked|sub|sine|808|reese|acid|finger(?:ed)?) bass)\\b")[1]; b.isNotEmpty() && has (t, L"\\b(suits?|better|instead|rather|than|change|swap|switch|replace|try|prefer|sound like|real|fits?|would be|turn)\\b") && ! has (t, L"\\b(louder|quieter|too (loud|quiet))\\b"))
    {
        out.commands.add ("change the bass to a " + b);
        return out;
    }
    const bool part = has (t, L"\\b(melody|hook|riff|tune|bass ?line|chords?|progression|top ?line|motif|groove|pattern|idea|notes)\\b");
    const auto thing = [&]() -> String
    {
        return has (t, L"\\bbass( ?line)?\\b") ? "bass line" : has (t, L"\\b(chords?|progression|pad|harmony)\\b") ? "chords" : has (t, L"\\b(melody|hook|riff|tune|lead|top ?line|motif)\\b") ? "melody" : has (t, L"\\b(drums?|beat|groove)\\b") ? "drums" : String();
    };
    if (thing().isNotEmpty() && has (t, L"\\b(another|new|second|alternative|different|other)\\b") && has (t, L"\\b(keep|without (losing|touching|changing|deleting)|leave the|do not (lose|delete|touch|change)|as well as|next to)\\b") && has (t, L"\\b(one i have|current|old|existing|what (i|is)|this one|that one|the one|original|first one|(one|what|melody|bass ?line|chords|beat) i (already )?have)\\b"))
    {
        out.commands.add ("write a new " + thing() + " in a new pattern");
        return out;
    }
    if (has (t, L"\\b(chords?|progression|harmony)\\b") && ! make && has (t, L"\\b(jazz(y|ier)|richer|lush(er)?|fancier|7ths?|9ths?|colou?rful|sophisticated|more complex|fuller chords|extended)\\b"))
    {
        out.commands.add ("add 7ths to the chords");
        return out;
    }
    if (has (t, L"\\b(chords?|progression|harmony)\\b") && ! has (t, L"\\b(louder|quieter|reverb|volume|cut off|longer|shorter|wider)\\b"))
    {
        const bool happy = has (t, L"\\b(too|so|feels?|sounds?) (sad|dark|gloomy|depressing|heavy|serious|moody)\\b|\\b(smile|cheer)\\b") || (has (t, L"\\b(happier|happy|cheerful|uplifting|joyful|hopeful|brighter|sunnier|upbeat|positive|major)\\b") && ! has (t, L"\\b(too|so|less) (happy|cheerful|uplifting|joyful|bright|upbeat|sunny|positive)\\b"));
        const bool sad = ! happy && (has (t, L"\\btoo (happy|cheerful|uplifting|joyful|upbeat|sunny|positive|cheesy|bright)\\b") || has (t, L"\\b(sadder|sad|melanchol(y|ic)|darker|moodier|moody|emotional|gloomier|heartbreak|bittersweet|minor|depressing|wistful|somber|tragic)\\b"));
        if ((happy || sad) && ! make)
        {
            out.commands.add (happy ? "change the chords to something happy" : "change the chords to something sad");
            return out;
        }
    }
    if (has (t, L"\\bmelody\\b") && ! make && has (t, L"\\b(sadder|happier|darker mood|more (emotional|melancholic|hopeful|cheerful))\\b"))
    {
        out.commands.add ("change the melody to something " + String (has (t, L"\\b(happier|hopeful|cheerful)\\b") ? "happy" : "sad"));
        return out;
    }
    if (has (whole, L"\\b(another|new|second)\\b.*\\b(pattern of (its|their) own|(its|their) own pattern|separate pattern)\\b"))
        if (const auto line = match (whole, L"\\b(melody|hook|bass ?line|bass|chords|drums|beat)\\b")[1]; line.isNotEmpty())
        {
            out.commands.add ("write a new " + (line.startsWith ("bass") ? String ("bass line") : line == "hook" ? String ("melody") : line) + " in a new pattern");
            return out;
        }
    if (has (t, L"\\b(melody|bass( ?line)?|chords)\\b") && has (t, L"\\b(another|new|second|different)\\b") && has (t, L"\\b(pattern of (its|their) own|(its|their) own pattern|separate pattern|new pattern|another pattern)\\b"))
    {
        out.commands.add ("write a new " + thing() + " in a new pattern");
        return out;
    }
    if (const bool bored = has (t, L"\\b(daring|adventurous|surprising melody|baby steps|resolves?|find (?:me )?(?:a|an|another)|another 1|another one|(trade|swap|exchange|replace) (it|them|the \\w+|this|that) (for|with) (something|another)|toy shop|need a (?:pair|set) that|cheap|answers the (?:melody|lead)|enough of|tired of|sick of|bored (of|with|by)|(so|am|getting|really) over (this|that|the)|do not (?:really )?(like|love|dig)|(any|got) (other|others|any others)|different (instrument|sound|synth|sample)|another (instrument|sound|sample)|hate|can not stand|not feeling|not into|forgettable|boring|bland|generic|uninspired|lame|weak idea|goes nowhere|not (?:very |that )?(catchy|memorable|interesting)|catchier|more (memorable|interesting|catchy)|something (else|different|better|fresh)|a different one|come up with (?:a|an|something)|rewrite|redo|surprise me)\\b"); bored && ! has (t, L"\\b(beat|song|track|everything)\\b.*\\b(boring|bland)\\b") && (! others.list.empty() || part) && ! others.all)
    {
        const auto what = thing();
        const bool drum = ! others.list.empty() && ! pitched (others.list.front());
        const bool notes = has (t, L"\\b(melody|hook|riff|tune|bass ?line|chords|progression|catch(y|ier)|top ?line|motif|notes|rhythm|pattern|idea|goes nowhere)\\b") && ! has (t, L"\\b(sound|synth|sample|patch|preset|instrument|timbre|others?|ringtone|toy|sounds? (?:like|as))\\b");
        if (has (t, L"\\bchange (it|that|them)$") && others.list.size() == 1)
            out.commands.add ("change the " + nameOf (others.list.front()));
        else if (notes && ! drum && what.isNotEmpty())
            out.commands.add ("change the " + (what == "bass line" ? String ("bass line") : what));
        else if (! others.list.empty() && ! others.drums)
            out.commands.add ("change the sound of the " + nameOf (one (core, others)));
        else if (others.drums || what == "drums")
            out.commands.add ("change the drums");
        if (! out.commands.isEmpty())
        {
            // "find me another one and turn the clap down": what comes after it
            const auto later = StringArray::fromLines (replaced (core, L"\\s*(?:[;.!?]+(?=\\s|$)|,|\\band\\b)\\s*", L"\n"));
            StringArray rest;
            bool past = false;
            for (auto& c : later)
            {
                if (past && ! has (c, L"^(like|so|that|which|because|something|it (is|sounds))\\b"))
                    rest.add (c);
                past = past || has (c, L"\\b(another|other|different|new|change|swap|trade|replace|exchange|switch)\\b");
            }
            const auto more = rest.isEmpty() ? StringArray() : soundWishes (rest.joinIntoString (", "), S, others.list.empty() ? juce::var() : one (core, others));
            for (int i = more.size(); --i >= 0;) // (first, while it still has its name)
                out.commands.insert (0, more[i]);
            return out;
        }
    }

    // --- one hit in a certain place: "only one open hat, right before the loop starts over"
    if (const auto tg = nearestAfter (core, S); tg.list.size() == 1 && ! pitched (tg.list.front()) && has (t, L"\\b(only|just|single|once)\\b.*\\b(1|one|once|single)\\b|\\b(a single|just once|only once)\\b") && has (t, L"\\b(per|each|every|a) (bar|loop|pattern)\\b|\\bat the (very )?(end|start|beginning)\\b|\\b(before|when) (the|it) (loop|pattern|bar)?\\b"))
    {
        out.commands.add ("put the " + nameOf (tg.list.front()) + " only on step " + (has (t, L"\\b(start|beginning|first|downbeat)\\b(?! over| again)") ? "1" : "15"));
        return out;
    }

    const int sofar = out.commands.size();
    for (auto& c : StringArray::fromLines (replaced (core, L"\\s*(?:[;.!?]+(?=\\s|$)|,|\\band\\b)\\s*", L"\n")))
        if (const auto tg = nearestAfter (c, S); tg.list.size() == 1 && ! pitched (tg.list.front()))
        {
            const auto n = nameOf (tg.list.front());
            if (has (c, L"\\b(on|every|each|all) (single )?(every |each |4 |of the )?(beats?|quarters?)\\b|\\b(4|four) (on|to|2) the floor\\b") && ! has (c, L"\\b(not|off|other|half|until|counts?) (on )?(every|beat|each)\\b|\\b(delay|reverb|louder|quieter)\\b"))
                out.commands.add ("put the " + n + " on every beat");
            else if (has (c, L"\\b(every|each|all|on) (the )?(single )?(16ths?|sixteenths?|steps?)\\b(?! \\d)"))
                out.commands.add ("put the " + n + " on every step");
            else if (has (c, L"\\b(every|each|all|on) (the )?(single )?(8ths?|eighths?)\\b"))
                out.commands.add ("put the " + n + " on every other step");
            else if (has (c, L"\\b(take|leave|drop|remove|keep|move)\\b.*\\b(off|out of|from) (the |beat )?(1|one|first beat|downbeat)\\b"))
                out.commands.add ("no " + n + " on step 1");
            else if (has (c, L"\\b(extra|1 more|another|additional|pick.?up|squeeze|sneak)\\b") && has (c, L"\\b(right |just )?before (the|it) (loop|pattern|bar|end|beat|repeats|starts|comes)\\b|\\bat the (very )?end\\b"))
                out.commands.add ("add a " + n + " on step 15");
            else if (has (c, L"\\b(syncopated|marching|different (rhythm|pattern)|off.?beats? feel|new rhythm|(boring|predictable|basic|plain|repetitive) (rhythm|pattern))\\b"))
                out.commands.add ("change the " + n + " pattern");
            else if (has (c, L"\\b(on|between).*\\boff.?beats?\\b"))
                out.commands.add ("put the " + n + " on the offbeats");
        }
    if (out.commands.size() == sofar && has (t, L"\\bon the off.?beats?\\b"))
        if (const auto tg = nearestAfter (core, S); tg.list.size() == 1 && ! pitched (tg.list.front()))
            out.commands.add ("put the " + nameOf (tg.list.front()) + " on the offbeats");
    if (out.commands.size() > sofar)
        return out;

    // "the bass should lock in with the kick"
    if (has (t, L"\\bbass\\b") && has (t, L"\\bkick\\b") && has (t, L"\\b(lock(s|ed)?|line(s|d)? up|sync(s|ed)?|same (time|moments?|rhythm|places|hits)|follow(s|ing)?|together with)\\b") && ! has (t, L"\\b(fight|clash|not|duck|side.?chain|too loud)\\b"))
    {
        out.commands.add ("make the bass follow the kick");
        return out;
    }

    // --- the kick and the bass in each other's way
    if (has (t, L"\\b((each|every) time|whenever|when(ever)?|after (each|every)|as) (the )?kick\\b.*\\b(aside|gasps?|breathes?|dips?|down|room|moment|space|out of)\\b|\\b(pumping|breathing)\\b|\\b(vanish|disappear|gasp|breathe|dip|duck)\\w* (each|every|after|when)\\w*( time)? (the |every |each )?kick\\b|\\b(side.?chain|duck(ing)?|pump(ing)?)\\b|\\b(step(ping)? on|fight(ing)?|clash(ing)?|compet(e|ing)|get(ting)? in (each other'?s|the) way|bump(ing)? into) (?:each other|one another|with)?\\b") && ! has (t, L"\\b(no|off|stop|remove|without)\\b.*\\b(side.?chain|duck|pump)") && has (t, L"\\b(kick|bass|808|side.?chain|duck(ing)?|pump(ing)?)\\b"))
    {
        const auto bass = targetsIn ("bass", S);
        const auto who = targetsIn (replaced (match (t + " ", L"^.*\\b(?:side.?chain|duck)\\b(.*?)(?:\\bto\\b|\\bwhen\\b|\\bunder\\b|\\bagainst\\b|,|$)")[1], L"\\bkicks?\\b", L" "), S);
        out.commands.add ("sidechain the " + (! who.list.empty() && ! who.all ? nameOf (who.list.front()) : bass.list.empty() ? String ("bass") : nameOf (bass.list.front())) + " to the kick");
        core = replaced (core, L"\\b(since|because|as|the)?\\b[^.,;]*\\b(side.?chain|duck|step(ping)? on|fight(ing)?|clash(ing)?)\\b(?: (?:each other|them|it|one another|the \\w+(?: to the \\w+)?))*", L" ");
        if (! has (core, L"\\b(and|also|too|as well|then)\\b"))
            return out;
    }

    // --- the feel of the whole thing
    if (make)
        return out;
    if (everyone.list.empty() || everyone.all || everyone.master || everyone.drums)
    {
        // "push it up by 4 BPM"
        if (const auto by = match (t, L"\\bby (?:about |around )?(\\d{1,2}) ?(?:bpm|beats)\\b|\\b(\\d{1,2}) ?bpm (?:faster|slower|more|less|up|down)\\b"); ! by.isEmpty())
        {
            const int n = by[1].isNotEmpty() ? by[1].getIntValue() : by[2].getIntValue();
            out.commands.add ("tempo " + String (js::toNumber (js::get (S, "bpm")) + (has (t, L"\\b(slower|down|less|lower|reduce|back)\\b") ? -n : n)));
            return out;
        }
        // "faster and with more swing"
        StringArray feel;
        const auto parts = StringArray::fromLines (replaced (t, L"\\s*([.!?](?=\\s|$)|,|;|\\band\\b|\\bbut\\b)\\s*", L"\n"));
        for (auto& p : parts)
            if (const auto f = feelOf (p, everyone.drums); f.contains ("swing") || f.contains ("faster") || f.contains ("slower"))
                feel.addIfNotAlreadyThere (f);
        if (feel.size() != 2 || (feel.joinIntoString (" ").contains ("faster") && feel.joinIntoString (" ").contains ("slower")))
        {
            const auto f = feel.size() == 1 ? feel[0] : feelOf (t, everyone.drums);
            feel.clear();
            if (f.isNotEmpty())
                feel.add (f);
        }
        const bool timed = std::any_of (out.commands.begin(), out.commands.end(), [] (auto& c) { return c.startsWith ("tempo"); });
        for (auto& f : feel)
            if (! timed || f.contains ("swing"))
                out.commands.addIfNotAlreadyThere (f);
        // "slow it and soften the drums"
        if (! out.commands.isEmpty() && everyone.drums)
            for (auto& more : soundWishes (core, S, {}))
                out.commands.addIfNotAlreadyThere (more);
        if (! out.commands.isEmpty())
            return out;
    }
    else // "slower, and let the chords ring out more"
        for (auto& c : StringArray::fromLines (replaced (core, L"\\s*(?:[;.!?]+(?=\\s|$)|,|\\band\\b|\\bbut\\b|\\bthen\\b)\\s*", L"\n")))
            if (const auto f = feelOf (c, false); f.contains ("swing") && has (c, L"\\b(swings?|swinging|shuffled?|straight|groove|bouncy|bouncier)\\b"))
            {
                out.commands.add (f);
                return out;
            }
            else if (f.isNotEmpty() && targetsIn (c, S).list.empty() && ! has (c, L"\\b(it|they|them|that part|this part|part)\\b|^like\\b"))
                out.commands.addIfNotAlreadyThere (f);

    // --- the sounds, one clause at a time
    out.commands.addArray (soundWishes (core, S, {}));
    // a level for one that says nothing else: "pad down to like 40 percent"
    if (out.commands.isEmpty() && everyone.list.size() == 1 && num < 16)
        if (const double p = percent (t); p >= 0)
            out.commands.add ("set the volume of the " + nameOf (everyone.list.front()) + " to " + String (p) + "%");
    return out;
}
} // namespace bb::assistant
