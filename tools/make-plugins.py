"""Builds data/plugins.json, the list of free plug-ins, from data/plugins/*.jsonl (one plug-in a line).

    python tools/make-plugins.py

Every plug-in was looked up on its maker's own page in December 2026: free, for Windows, as VST3. `direct` (an official
release file with its size and SHA-256) is only there for open-source plug-ins; the file was opened and holds a Windows
VST3. The picks below are Beatbench's own advice, not the makers'. Checks everything it can and stops at a mistake.
"""
import json
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "data" / "plugins"
KINDS = "synth sampler drums keys orchestral bass guitar ethnic texture eq compressor limiter reverb delay modulation distortion lofi vocal pitch stereo filter transient sidechain multi meter utility".split()
DROP = {("creative", "peakeater"), ("creative", "airwindows-consolidated"), ("creative", "gate-12"), ("creative", "reason-rack-free")}  # (listed twice)
NO_INSTALL = {"tumult", "jdrummer"}  # (hundreds of megabytes with samples to place by hand)

# set: title, genre tag (or ""), what it's for, [id: why]
PICKS = {
    "start": ("Every song: the basics", "", "A mixing kit that covers almost everything", "tdr-nova: The one EQ to have: cuts mud and tames harsh notes; tdr-kotelnikov: Clean compressor that evens things out without being heard; valhalla-supermassive: Huge, beautiful spaces and echoes; saturation-knob: One knob that makes thin sounds warm; loudmax: Two sliders to make the finished song loud; youlean-loudness-meter: Shows how loud your song is next to released ones; voxengo-span: Shows which notes and noises take up the space; vital: A synth that can make nearly any modern sound"),
    "video": ("Dreamy electronic", "", "Washed-out pads, chopped vocals and broken-up textures over a deep beat", "vital: The big modern synth for the top line; valhalla-supermassive: The endless, ethereal space behind everything; slate-fresh-air: Crisp, airy top on vocal chops; khs-bitcrush: Crunches a pad or the whole song for a messy moment; khs-flanger: The slow swirl on a sampled pad; emergence: Turns any sample into a cloud of grains; graillon-3-free: Shifts a sample a few cents or a whole octave; slate-submerge: Makes the pads duck under the kick; ao-busterse: Glues the bass and drums together"),
    "vocals": ("Vocals and vocal chops", "", "From a raw recording to a finished voice", "graillon-3-free: Tunes a voice, gently or robotic; mautopitch: Simple automatic tuning; t-de-esser-2: Softens sharp S sounds; tdr-nova: Takes out rumble and boxy tones; uad-la-2a: Smooth, classic levelling for voices; slate-fresh-air: Adds air and shine; vocal-doubler: Makes one voice sound like two; valhalla-supermassive: Long throws behind single words; tal-vocoder: The robot choir sound"),
    "trap": ("Trap", "trap", "", "808xd: Deep, sliding 808s; 808-bass-module-5-lite: More 808s, ready to play; speedrum-lite: Pads for your own drum hits; saturation-knob: Lets the 808 be heard on a phone; peakeater: Clips drums so they hit hard and stay loud; initial-clipper-2: Loud 808s without the crackle; graillon-3-free: The tuned voice of modern trap; time-12: Half-time and stutter tricks on a melody; valhalla-supermassive: Space for dark bells and pads"),
    "drill": ("Drill", "drill", "", "808xd: Gliding 808s, the heart of drill; creepy-piano-3-lite: Dark piano for the melody; lofi-flute: Eerie flute lines; decent-sampler: Free choirs, strings and pianos to sample; peakeater: Keeps the hard drums under control; saturation-knob: Grit for the slides; valhalla-supermassive: A cold, wide space; graillon-3-free: Pitched voices in the background"),
    "phonk": ("Phonk", "phonk", "", "cramit: Crushes the drums the way phonk wants it; 808-bass-module-5-lite: Heavy 808s; horror-box-3-lite: Horror sounds for the background; simplestutter: Repeats and chops of old vocals; time-12: Slowed and stuttered loops; izotope-vinyl: The old tape and record sound; khs-distortion: Blown-out bass and cowbells; geonkick: Build your own cowbell and kick"),
    "hip hop": ("Hip hop", "hip hop", "", "intersect: Slices a sample over the keys; speedrum-lite: Finger-drum your own hits; izotope-vinyl: Dust and crackle; ao-poortec: The fat low end of an old EQ; chow-tape-model: Warmth of a real tape machine; splice-instrument: Soft pianos and strings to play yourself; tdr-nova: Cleans up a sample; ao-varimoon: Holds the whole beat together"),
    "lofi": ("Lofi", "lofi", "", "decent-sampler: Hundreds of free felt pianos and toys; mel-lofi: Wobbly tape keys; cassette-roads: Electric piano from a cassette; lofi-keys-clark: Worn, cosy keys; vinyl-guitar-2: Dusty guitar loops and notes; izotope-vinyl: Record crackle and wear; chow-tape-model: Real tape behaviour; pitch-drift: Lets the pitch wander like an old player; aelapse: Tape echo with a spring behind it"),
    "rnb": ("R&B", "rnb", "", "sweetcase: Soft suitcase electric piano; polymax: Lush, warm synth chords; klanghelm-mjuc-jr: Smooth tube compression; uad-la-2a: Silky vocals; slate-fresh-air: Air on the voice; graillon-3-free: Gentle tuning; tal-chorus-lx: Wide, glossy chords; valhalla-supermassive: Long, soft tails; tdr-vos-slickeq: A sweet, musical EQ"),
    "house": ("House", "house", "", "jc303: The squelching acid bass; kr-106: Classic house chords and basses; triaz-player: Layered club drums; slate-submerge: The pump under the kick; gate-12: Rhythmic pumping and gating; ao-busterse: Glue for the whole groove; a1stereocontrol: Keeps the bass in the middle; valhalla-supermassive: Big spaces for breakdowns"),
    "techno": ("Techno", "techno", "", "jc303: Acid lines; geonkick: Make your own kick drum from nothing; surge-xt: Endless drones, stabs and noises; obliterate: Drive it until it breaks; ruina: Dark, heavy distortion; roughrider3: Pumping, aggressive compression; basslane: A solid, narrow low end; valhalla-freq-echo: Weird, moving echoes"),
    "trance": ("Trance", "trance", "", "sawstar: Stacks of saws for the big lead; surge-xt: Plucks, pads and leads; vital: Modern supersaws; kilohearts-trance-gate: The chopped pad; gate-12: Draw your own gate and pump; polyverse-wider: Makes a lead huge, and still fine in mono; valhalla-supermassive: Endless tails; tal-reverb-4: A bright, soft-tailed plate"),
    "dnb": ("Drum and bass", "dnb", "", "vital: Reese and neuro basses; gorilla-bass: Ready-made growls; subforge: Clean, heavy sub; fire: Distortion for each part of the sound; xfer-ott: The squashed, loud sound of modern bass music; basslane: Keeps the sub in the middle; glitch-2: Chops and mangles the breaks; kilohearts-transient-shaper: Snappier breaks"),
    "uk garage": ("UK garage", "uk garage", "", "gorilla-bass: Wobbling, round basses; exakt-lite: Simple FM basses and bells; kr-106: Warm chord stabs; speedrum-lite: Shuffled drums from your own hits; filt-r: Moving filters in time; intersect: Cut up vocals; graillon-3-free: Pitched-up voices; tal-reverb-4: A bright plate for snares and vocals"),
    "dubstep": ("Dubstep", "dubstep", "", "vital: Growls and wobbles; xfer-ott: Everything up front; trash-lite: Vicious distortion; fire: Distort only the part you want; filt-r: Wobbles in time; kilohearts-dynamics: Three-band squash; khs-formant-filter: Makes a bass talk; subforge: The sub under it; peakeater: Loud drums without mush"),
    "jersey club": ("Jersey club", "jersey club", "", "speedrum-lite: Load your kicks and bed squeaks; simplestutter: Quick vocal repeats; intersect: Chop a vocal over the keys; graillon-3-free: Pitch voices up; kilohearts-transient-shaper: Kicks that knock; time-12: Rhythm tricks; saturation-knob: A fuller kick"),
    "afro": ("Afrobeats", "afro", "", "ripplerx: Mallets, bells and skins modelled from real things; esw-kalimba: A sweet thumb piano; dexed: Glassy bells and basses; ample-guitar-m-lite: Clean, plucked guitar; tal-chorus-lx: Shimmer on guitars and keys; slate-fresh-air: Air on the vocals; graillon-3-free: The gently tuned voice; tal-reverb-4: A bright plate"),
    "amapiano": ("Amapiano", "amapiano", "", "dexed: FM basses: the start of a log drum; ripplerx: Woody, struck sounds; esw-kalimba: Light melodies; sweetcase: Jazzy electric piano chords; kilohearts-transient-shaper: Gives a log drum its knock; saturation-knob: Lets it growl; valhalla-supermassive: Wide pads behind the shakers"),
    "reggaeton": ("Reggaeton", "reggaeton", "", "speedrum-lite: Your own dembow hits; vital: Leads and plucks; mautopitch: The tuned voice; graillon-3-free: More control over it; 808xd: Bass that slides; slate-fresh-air: A bright vocal on top; valhalla-supermassive: Vocal throws; peakeater: Drums that hit"),
    "reggae": ("Reggae and dub", "reggae", "", "socalabs-organ: The bubbling organ; ample-bass-p-lite: A round, real bass; dusk-tape-echo-2: Tape echo to play like an instrument; nastydla-mkiii: Warm, worn echoes; klanghelm-tens-jr: Real spring reverb splash; valhalla-freq-echo: Dub sirens and spirals; full-bucket-phaser: Slow swirl on the skank; chow-tape-model: Old studio warmth"),
    "pop": ("Pop", "pop", "", "analog-lab-play: Polished sounds, ready to go; vital: Modern leads and plucks; slate-fresh-air: The expensive-sounding top end; vocal-doubler: Wide choruses; graillon-3-free: Tuning; magic7: A classic, glossy reverb; ozone-imager: Wider without losing the middle; tdr-nova: Makes room for the voice"),
    "hyperpop": ("Hyperpop", "hyperpop", "", "vital: Sharp, shiny leads; xfer-ott: Turns everything up; graillon-3-free: Extreme tuning and pitch; alter-ego: Sings what you type; lese-codec: Broken phone-call sound; maim: Ruins audio the way an MP3 does; glitch-2: Chops it to pieces; locd: Bold distortion; papu: Game console bleeps"),
    "synthwave": ("Synthwave", "synthwave", "", "tyrell-n6: The warm 80s all-rounder; ob-xf: Big brass and pads; kr-106: The famous chorus synth; dexed: Bells and electric pianos of 1985; drumtraqs: The drum machine of the time; ssl-gateverb: The huge, cut-off snare; tal-chorus-lx: Instant width; tal-reverb-4: A vintage plate; bpb-dirty-vhs: Worn video tape"),
    "disco": ("Disco", "disco", "", "ample-bass-p-lite: Octave bass lines; oxid: Strings and brass like a 70s string machine; the-deputy: Vintage organ and strings; tal-vocoder: Robot voices; tal-chorus-lx: Shimmering guitars and strings; ao-varimoon: Smooth glue; full-bucket-phaser: The slow sweep; a1stereocontrol: Bass in the middle, strings wide"),
    "funk": ("Funk", "funk", "", "ample-bass-p-lite: A real bass to slap around; ca-72: A fat, round synth bass; sweetcase: Electric piano; full-bucket-phaser: The 70s swirl; epicplate-mkii: A lively plate; tdr-vos-slickeq: A warm mixing-desk EQ; tal-filter-2: A filter that moves in time; kilohearts-transient-shaper: Tight drums"),
    "jazz": ("Jazz", "jazz", "", "soundpaint: A real piano, played softly or loudly; splice-instrument: Soft pianos, strings and choirs; ample-bass-p-lite: Bass lines; room-reverb: A believable room; ro-gold: A warm, golden plate; klanghelm-mjuc-jr: Gentle levelling; baxtereq: Soft, open top and bottom"),
    "bossa nova": ("Bossa nova", "bossa nova", "", "ample-guitar-m-lite: The guitar that leads it; bucket-pops: Soft, old rhythm box; ample-bass-p-lite: A round bass; room-reverb: A small, warm room; sweetcase: Electric piano; ro-gold: Smooth plate for the voice; chow-tape-model: The sound of an old record"),
    "rock": ("Rock", "rock", "", "mt-power-drum-kit-2: A real kit with ready grooves; neural-amp-modeler: Captures of real amps, thousands free; guitar-rig-7-player: Amp and pedals in one; modo-bass-2-cs: A modelled electric bass; uad-1176-classic: Punch on drums and vocals; tdr-molotok: Rough, lively compression; ao-britchannel: A British mixing desk; dragonfly-reverb: Rooms and halls"),
    "metal": ("Metal", "metal", "", "neural-amp-modeler: Real high-gain amps; emissary: A fierce amp made for metal; the-anvil: Tight, modern gain; eloy-drums-free: Drums that cut through; tdr-nova: Tames a harsh guitar; slate-monster: Smashed drum rooms; modo-bass-2-cs: Bass to put under it; nrr-1: Another roaring amp"),
    "country": ("Country", "country", "", "ample-guitar-m-lite: A strummed and picked acoustic; mt-power-drum-kit-2: A natural kit; qingx-clean-amp: Sparkling clean guitar; uad-1176-classic: Even vocals; uad-la-2a: Smooth vocals; tal-reverb-4: A bright plate; dragonfly-reverb: A natural room; ample-bass-p-lite: Simple, solid bass"),
    "cinematic": ("Cinematic", "cinematic", "", "bbc-so-discover: A whole orchestra; sine-player: Full orchestra chords under one key; kontakt-player: The big sample player, with free sounds; mndala: Instruments from all over the world; synful-orchestra: Strings and winds that play like people; valhalla-supermassive: Enormous spaces; dragonfly-reverb: Concert halls; mconvolutionez: Real rooms; emergence: Clouds from any sound"),
    "ambient": ("Ambient", "ambient", "", "valhalla-supermassive: The sound of ambient, free; vorago: Slow, deep drones; decent-sampler: Odd and lovely free instruments; paulxstretch: Stretches a second into an hour; emergence: Grains and clouds; reverie: Tuned strings that ring along with anything you play; valhalla-space-modulator: Strange, slow flanging; epicclouds: A soft, foggy reverb; fb-3300: Giant vintage pads"),
}


def fail(s):
    raise SystemExit(s)


def main():
    out, seen = [], {}
    for name in ("instruments", "mixing", "creative"):
        for line in (SRC / (name + ".jsonl")).read_text(encoding="utf-8").splitlines():
            d = json.loads(line)
            if (name, d["id"]) in DROP:
                continue
            if d["id"] in seen:
                fail("twice: " + d["id"])
            seen[d["id"]] = d
            if d["kind"] not in KINDS or not d["page"].startswith("https://") or not d["what"] or len(d["what"]) > 120:
                fail("check " + d["id"])
            e = {k: d[k] for k in ("id", "name", "maker", "kind", "instrument", "what", "uses", "genres", "page", "account")}
            for k in ("license", "note"):
                if d.get(k):
                    e[k] = d[k]
            if d.get("os_note"):
                e["note"] = (d["os_note"] + ". " + e.get("note", "")).strip().replace("..", ".")
            e["match"] = d.get("match") or [d["name"]]
            x = d.get("direct") or {}
            if x.get("url") and d["id"] not in NO_INSTALL:
                if not re.fullmatch(r"https://github\.com/[^/]+/[^/]+/releases/download/[^\s]+\.zip", x["url"]) or not re.fullmatch(r"[0-9a-f]{64}", x["sha256"].lower()) or not d.get("license"):
                    print("no install (address or licence):", d["id"], x["url"], d.get("license"))
                else:
                    e["direct"] = {"url": x["url"], "sha256": x["sha256"].lower(), "bytes": x["bytes"], "version": x["version"]}
            out.append(e)
    sets = []
    for key, (title, genre, what, picks) in PICKS.items():
        items = []
        for p in picks.split("; "):
            i, _, why = p.partition(": ")
            if not why.strip():
                continue
            if i not in seen:
                fail(f"{key}: no plug-in {i}")
            items.append({"id": i, "why": why})
        sets.append({"id": key, "title": title, "genre": genre, "what": what, "picks": items})
    out.sort(key=lambda e: e["name"].lower())
    text = "{\"generatedBy\": \"tools/make-plugins.py\", \"looked\": \"December 2026\",\n\"sets\": [\n" + ",\n".join(json.dumps(s, ensure_ascii=False) for s in sets) + "\n],\n\"plugins\": [\n" + ",\n".join(json.dumps(e, ensure_ascii=False) for e in out) + "\n]}\n"
    json.loads(text)
    (ROOT / "data" / "plugins.json").write_text(text, encoding="utf-8", newline="\n")
    print(len(out), "plug-ins,", sum("direct" in e for e in out), "with one-click install,", len(sets), "sets,", len(text) // 1024, "KB")


main()
