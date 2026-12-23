"""Builds the recorded ("organic") instruments: data/instruments.json and assets/instruments.zip.

    pip install numpy soundfile
    python tools/make-instruments.py <cache folder>

Downloads the recordings listed below from their public repositories into the cache folder, then for each one: mono,
44.1 kHz, trimmed, levelled, its real pitch measured (file names count octaves differently), held notes looped with
a crossfade, saved as Ogg Vorbis. Sources and licences: THIRD_PARTY.json. Run again after changing the list; the
results are committed, so building the app doesn't need this.
"""
import colorsys
import concurrent.futures as cf
import io
import json
import math
import pathlib
import re
import statistics
import sys
import time
import urllib.parse
import urllib.request
import zipfile

import numpy as np
import soundfile as sf

ROOT = pathlib.Path(__file__).resolve().parent.parent
SR = 44100
REPOS = {  # short name: owner/repository/commit-or-branch
    "vcsl": "sgossner/VCSL/master", "vsco": "sgossner/VSCO-2-CE/master",
    "nylon": "freepats/spanish-classical-guitar/main", "clean": "freepats/electric-guitar-FSBS-clean/main", "jazz": "freepats/electric-guitar-FSBS-jazz/main",
    "drive": "freepats/electric-guitar-FSBS-dist1/main", "ebass": "freepats/electric-bass-YR/main", "uke": "freepats/ukulele1/main", "hang": "freepats/hang-D-minor/main",
    "acc": "freepats/button-accordion-HN/main", "wperc": "freepats/world-percussion/main",
    "ganjo": "sfzinstruments/ganjo/main", "meat": "sfzinstruments/karoryfer.meatbass/master", "body": "sfzinstruments/body_percussion/main", "erhu": "sfzinstruments/aliexpress-erhu/main",
    "virt": "sfzinstruments/virtuosity_drums/master", "rusty": "sfzinstruments/karoryfer.big-rusty-drums/main", "frank": "sfzinstruments/karoryfer.frankensnare/main",
    "steel": "sfzinstruments/jlearman.SteelDrum/main", "rhodes": "sfzinstruments/jlearman.jRhodes3d/HEAD",
}
N = r"(?P<n>[A-Ga-g][#b]?)(?P<o>-?\d)?"  # a note in a file name
ZI, ST, ME = "Chordophones/Zithers/", "Idiophones/Struck Idiophones/", "Membranophones/Struck Membranophones/"

# id, name, category, description, tags, how it plays, [layers, soft to loud: (repository, pattern[, second mic pattern])], options
#   how: "pluck" rings out until the note ends, "hold" loops while the note is held, "hit" plays through (drums)
#   options: sec (longest), every (semitones between notes), rel (release seconds), named (notes whose file has the wrong name), cents (by note, where the measurement fails), skip (bad notes), whole (keep its start as recorded)
I = [
    # --- keys
    ("grand", "Concert Grand", "Keys", "A real grand piano, recorded close (a Steinway B)", "piano steinway acoustic grand soul ballad", "pluck",
     [("vcsl", ZI + "Grand Piano, Steinway B/Sus/.*_" + N + "_vl2_rr1"), ("vcsl", ZI + "Grand Piano, Steinway B/Sus/.*_" + N + "_vl4_rr1")], dict(sec=6, every=4, rel=.18)),
    ("knight", "Upright Piano", "Keys", "A real upright piano, warm and homely (a Knight)", "piano acoustic upright lofi hiphop", "pluck",
     [("vcsl", ZI + "Upright Piano, Knight/Sustains/Player_vl1_rr1_" + N), ("vcsl", ZI + "Upright Piano, Knight/Sustains/Player_vl2_rr1_" + N)], dict(sec=5, every=4, rel=.16)),
    ("rhodes", "1977 Tine Piano", "Keys", "A real electric piano from 1977 (a Rhodes)", "electric piano rhodes ep soul rnb neo lofi", "pluck",
     [("rhodes", r"-mono/A_\d+_+" + N + r"_2\."), ("rhodes", r"-mono/A_\d+_+" + N + r"_4\.")], dict(sec=5, every=4, rel=.15)),
    ("harpsi", "French Harpsichord", "Keys", "A real French harpsichord", "baroque harpsichord classical trap", "pluck", [("vcsl", ZI + "Harpsichord, French/Sustains/.*_" + N + "_rr1")], dict(sec=3.5, every=4, rel=.1)),
    ("organ", "Pipe Organ", "Keys", "A church pipe organ at full voice", "organ church gospel cinematic", "hold", [("vcsl", "Aerophones/Edge-blown Aerophones/Pipe Organ/Loud/.*_" + N)], dict(every=5, rel=.3)),
    ("organsoft", "Quiet Pipe Organ", "Keys", "Soft pipes of a church organ", "organ church ambient soft", "hold", [("vcsl", "Aerophones/Edge-blown Aerophones/Pipe Organ/Quiet/.*_" + N)], dict(every=5, rel=.3)),
    ("accordion", "Button Accordion", "Keys", "A real button accordion", "accordion folk french", "hold", [("acc", "^Button Accordion HN " + N + r"\.")], dict(every=4, rel=.08)),
    # --- plucked
    ("nylon", "Spanish Guitar", "Plucks", "A real nylon-string classical guitar", "guitar acoustic nylon latin trap", "pluck", [("nylon", "samples/" + N)], dict(sec=4, every=3, rel=.12)),
    ("clean", "Electric Guitar", "Plucks", "A real electric guitar, clean", "guitar electric clean lofi rnb", "pluck",
     [("clean", "samples/bridge/" + N + r"_s\d_soft_01"), ("clean", "samples/bridge/" + N + r"_s\d_01")], dict(sec=4, every=3, rel=.1)),
    ("jazzg", "Jazz Guitar", "Plucks", "A real electric guitar, dark and round", "guitar electric jazz lofi mellow", "pluck",
     [("jazz", "samples/bridge/" + N + r"_s\d_soft_01"), ("jazz", "samples/bridge/" + N + r"_s\d_01")], dict(sec=4, every=3, rel=.1)),
    ("driveg", "Overdrive Guitar", "Plucks", "A real electric guitar through a driven amp", "guitar electric rock distortion metal", "pluck", [("drive", "samples/bridge/" + N + r"_s\d_01")], dict(cents={40: 0}, sec=4, every=3, rel=.08)),
    ("uke", "Ukulele", "Plucks", "A real ukulele", "ukulele guitar happy pop", "pluck", [("uke", "samples/" + N + r"\.")], dict(sec=2.5, every=2, rel=.1)),
    ("harp", "Concert Harp", "Plucks", "A real concert harp", "harp orchestral dreamy", "pluck", [("vcsl", "Chordophones/Composite Chordophones/Concert Harp/KSHarp_" + N + "_mf")], dict(sec=4, every=3, rel=.5)),
    ("banjo", "Banjo Guitar", "Plucks", "A six-string banjo, picked", "banjo folk country", "pluck", [("ganjo", "Common/Banjo_Common - " + N + r"\.")], dict(sec=2.5, every=3, rel=.08)),
    ("strumstick", "Strumstick", "Plucks", "A small three-string folk instrument", "folk dulcimer guitar", "pluck", [("vcsl", "Chordophones/Composite Chordophones/Strumstick/Finger/.*_Main_" + N + "_vl2")], dict(sec=3, every=3, rel=.12)),
    ("dantranh", "Dan Tranh", "Plucks", "A real Vietnamese zither", "asian zither koto guzheng world", "pluck", [("vcsl", ZI + "Dan Tranh/Normal/" + N + "_mf_1")], dict(sec=3.5, every=3, rel=.3)),
    ("psaltery", "Psaltery", "Plucks", "A plucked psaltery, bright and old", "medieval zither folk", "pluck", [("vcsl", ZI + "Psaltery, Bowed and Plucked/Pluck/.*_" + N + "_Main")], dict(sec=3.5, every=2, rel=.4)),
    # --- bass
    ("fbass", "Fingered Bass Guitar", "Bass", "A real bass guitar played with the fingers", "bass guitar electric funk soul", "pluck", [("ebass", "samples/finger/" + N + r"\.")], dict(sec=4, every=2, rel=.08)),
    ("pbass", "Picked Bass Guitar", "Bass", "A real bass guitar played with a pick", "bass guitar electric rock punk", "pluck", [("ebass", "samples/pick/" + N + r"\.")], dict(sec=4, every=2, rel=.08)),
    ("dbass", "Double Bass", "Bass", "A real double bass, plucked", "bass upright jazz lofi boom bap acoustic", "pluck",
     [("meat", "Samples/pizz/" + N + "_vl2_rr1"), ("meat", "Samples/pizz/" + N + "_vl4_rr1")], dict(sec=3, every=3, rel=.1)),
    ("bbass", "Bowed Double Bass", "Bass", "A real double bass played with the bow", "bass cinematic arco dark strings", "hold", [("meat", "Samples/arco/" + N + "_vl3_down")], dict(every=4, rel=.2)),
    # --- strings, brass, wind
    ("violins", "Violin Section", "Strings & Brass", "Real violins together, with vibrato", "strings orchestral violin cinematic", "hold", [("vsco", "Strings/Violin Section/susVib/.*_" + N + "_v2")], dict(every=3, rel=.35)),
    ("violas", "Viola Section", "Strings & Brass", "Real violas together, warm", "strings orchestral viola cinematic", "hold", [("vsco", "Strings/Viola Section/susvib/.*_" + N + "_v2")], dict(every=4, rel=.35)),
    ("celli", "Cello Section", "Strings & Brass", "Real cellos together, deep and rich", "strings orchestral cello drill cinematic", "hold", [("vsco", "Strings/Cello Section/susvib/susvib_" + N + "_v3")], dict(every=4, rel=.35)),
    ("violin", "Solo Violin", "Strings & Brass", "One real violin, with vibrato", "strings violin solo sad", "hold", [("vsco", "Strings/Solo Violin/Arco Vib/.*_" + N + "_f")], dict(every=3, rel=.2)),
    ("vpizz", "Violin Pizzicato", "Strings & Brass", "Real violins, plucked", "strings pizzicato orchestral", "pluck", [("vsco", "Strings/Violin Section/Pizz/.*_" + N + "_v2_rr1")], dict(sec=1.5, every=3, rel=.3)),
    ("cpizz", "Cello Pizzicato", "Strings & Brass", "Real cellos, plucked", "strings pizzicato orchestral", "pluck", [("vsco", "Strings/Cello Section/pizzT/.*_" + N + "_v2_RR1")], dict(sec=1.8, every=4, rel=.3)),
    ("vspic", "Short Violins", "Strings & Brass", "Real violins, short bouncing bows", "strings staccato spiccato drill orchestral", "pluck", [("vsco", "Strings/Violin Section/Spic/.*_" + N + "_v2_rr1")], dict(sec=1.2, every=3, rel=.3)),
    ("cspic", "Short Cellos", "Strings & Brass", "Real cellos, short bouncing bows", "strings staccato spiccato drill orchestral", "pluck", [("vsco", "Strings/Cello Section/spic/.*_?" + N + "_v2_RR1")], dict(sec=1.2, every=4, rel=.3)),
    ("erhu", "Erhu", "Strings & Brass", "A real Chinese two-string fiddle", "asian fiddle world solo", "hold", [("erhu", "Samples/sus/erhu_" + N + "_sus_rr1")], dict(every=3, rel=.15)),
    ("trumpet", "Trumpet", "Strings & Brass", "A real trumpet", "brass horn jazz", "hold", [("vsco", "Brass/Trumpet/sus/.*_" + N + "_v3")], dict(every=3, rel=.12)),
    ("mute", "Muted Trumpet", "Strings & Brass", "A real trumpet with a Harmon mute", "brass horn jazz lofi miles", "hold", [("vsco", "Brass/Trumpet/harmonM-sus/.*_" + N + "_v3")], dict(every=3, rel=.12)),
    ("tstab", "Trumpet Stabs", "Strings & Brass", "Short notes from a real trumpet", "brass horn staccato stab funk", "pluck", [("vsco", "Brass/Trumpet/stac/.*_" + N + "_v3_rr1")], dict(sec=1, every=3, rel=.12)),
    ("horn", "French Horn", "Strings & Brass", "A real French horn", "brass orchestral cinematic", "hold", [("vsco", "Brass/F Horn/sus/.*_" + N + "_(?:v2|(?<=[DF]4_)v1)")], dict(every=4, rel=.2)),
    ("trombone", "Trombone", "Strings & Brass", "A real tenor trombone", "brass drill horn", "hold", [("vsco", "Brass/Tenor Trombone/sus/.*_" + N + "_v2")], dict(every=4, rel=.15)),
    ("tuba", "Tuba", "Strings & Brass", "A real tuba", "brass low bass", "hold", [("vsco", "Brass/Tuba/sus/.*_" + N + "_v2")], dict(every=4, rel=.15)),
    ("sax", "Tenor Sax", "Strings & Brass", "A real tenor saxophone, with vibrato", "saxophone jazz soul smooth", "hold", [("vcsl", "Aerophones/Reed Aerophones/Tenor Saxophone/Vibrato/.*_" + N + "_var")], dict(cents={86: 25}, every=3, rel=.12)),
    ("realflute", "Concert Flute", "Strings & Brass", "A real flute, with vibrato", "flute woodwind trap drill", "hold", [("vsco", "Woodwinds/Flute/susvib/.*_" + N + "_v1_1")], dict(every=3, rel=.15)),
    ("clarinet", "Clarinet", "Strings & Brass", "A real clarinet", "woodwind jazz orchestral", "hold", [("vsco", "Woodwinds/Clarinet/susLong/.*_" + N + "_v2")], dict(every=4, rel=.12, named={90: 89})),
    ("oboe", "Oboe", "Strings & Brass", "A real oboe, with vibrato", "woodwind orchestral", "hold", [("vsco", "Woodwinds/Oboe/Vib/.*_" + N + "_v3")], dict(every=4, rel=.12)),
    ("bassoon", "Bassoon", "Strings & Brass", "A real bassoon", "woodwind orchestral low", "hold", [("vsco", "Woodwinds/Bassoon/vib/.*_" + N + "_v2_1")], dict(every=4, rel=.12)),
    ("recorder", "Recorder", "Strings & Brass", "A real baroque recorder", "flute woodwind medieval", "hold", [("vcsl", "Aerophones/Edge-blown Aerophones/Baroque Alto Recorder/SusVib/.*_" + N + "_rr1")], dict(every=3, rel=.1)),
    ("clayocarina", "Clay Ocarina", "Strings & Brass", "A real ocarina", "ocarina flute folk game", "hold", [("vcsl", "Aerophones/Edge-blown Aerophones/Ocarina, Typical/Sustains/SusVib/.*_" + N)], dict(every=3, rel=.1)),
    ("harmonica", "Harmonica", "Strings & Brass", "A real blues harp", "harmonica blues country", "hold", [("vcsl", "Aerophones/Free Aerophones/Harmonica-Hohner-Special20-C/Sustains/Vib/.*_" + N)], dict(every=3, rel=.08)),
    # --- mallets
    ("marimba", "Rosewood Marimba", "Mallets & Bells", "A real marimba", "marimba wood afro", "pluck", [("vcsl", ST + "Marimba/.*_" + N + "_med_01")], dict(sec=2, every=3, rel=.4)),
    ("vibes", "Jazz Vibraphone", "Mallets & Bells", "A real vibraphone with soft mallets", "vibes jazz lofi mellow", "pluck", [("vcsl", ST + "Vibraphone/Soft Mallets/.*_" + N + "_v2")], dict(sec=5, every=3, rel=.3)),
    ("glock", "Orchestra Bells", "Mallets & Bells", "A real glockenspiel", "glockenspiel bells bright", "pluck", [("vcsl", ST + "Glockenspiel/glock_medium_" + N)], dict(sec=3, every=4, rel=.5)),
    ("xylo", "Wooden Xylophone", "Mallets & Bells", "A real xylophone", "xylophone wood", "pluck", [("vcsl", ST + "Xylophone/Medium Mallets/.*_" + N + "_ff")], dict(sec=1.2, every=4, rel=.3)),
    ("tubular", "Orchestra Chimes", "Mallets & Bells", "Real tubular bells", "chimes church bells", "pluck", [("vcsl", ST + "Tubular Bells 1/chimes_" + N + "_f+_")], dict(sec=5, every=3, rel=.8)),
    ("handchime", "Hand Chimes", "Mallets & Bells", "Real hand chimes, pure and soft", "chimes soft ambient", "pluck", [("vcsl", ST + "Hand Chimes/sus_" + N)], dict(sec=4, every=4, rel=.6)),
    ("balafon", "Balafon", "Mallets & Bells", "A real West African balafon", "african afro wood world", "pluck", [("vcsl", ST + "Balafon/Traditional Mallet/.*_" + N + "_vl2")], dict(sec=1.2, every=3, rel=.3)),
    ("mbira", "Kenyan Kalimba", "Mallets & Bells", "A real thumb piano from Kenya", "kalimba mbira african lofi", "pluck", [("vcsl", "Idiophones/Plucked Idiophones/Kalimba, Kenya/.*_" + N + r"_k\d+_vl3")], dict(skip={83}, sec=3, every=2, rel=.4)),
    ("hang", "Hang Drum", "Mallets & Bells", "A real hang (handpan)", "handpan ambient world chill", "pluck", [("hang", "samples/" + N + "_03")], dict(sec=4, every=1, rel=.6)),
    ("steeldrum", "Steel Drum", "Mallets & Bells", "A real Caribbean steel drum", "steelpan caribbean tropical dancehall", "pluck", [("steel", r"flac/(?:SteelDrum|jsdb)_\d+_+" + N + r"_3\.")], dict(sec=2.5, every=3, rel=.4)),
    # --- drums: every hit is a little different (several recordings take turns)
    ("kick", "Live Kick", "Kicks", "A real jazz kit's kick drum", "acoustic live drum kit", "hit", [("virt", r"kickmic/kick/kickmic_kick_snoff_vl3_rr\d", ("kickmic", "oh", .5)), ("virt", r"kickmic/kick/kickmic_kick_snoff_vl4_rr\d", ("kickmic", "oh", .5))], dict(sec=.8)),
    ("kicklofi", "Lo-Fi Live Kick", "Kicks", "A real kick through an old microphone", "acoustic lofi dusty boom bap", "hit", [("virt", r"lofi/kick/lofi_kick_snoff_vl4_rr\d")], dict(sec=.7)),
    ("kick24", "Big 24 Kick", "Kicks", "A huge, old 24-inch kick drum", "acoustic rock boom live", "hit", [("rusty", r"kick_24/kick/kick/k_vl10_rr\d")], dict(sec=1)),
    ("snare", "Live Snare", "Snares", "A real jazz kit's snare", "acoustic live drum kit", "hit", [("virt", r"snaremic/snare/snaremic_snare_center_vl(5|6|7)\.", ("snaremic", "oh", .6)), ("virt", r"snaremic/snare/snaremic_snare_center_vl(12|13|14)\.", ("snaremic", "oh", .6))], dict(sec=.8)),
    ("snarelofi", "Lo-Fi Live Snare", "Snares", "A real snare through an old microphone", "acoustic lofi dusty boom bap", "hit", [("virt", r"lofi/snare/lofi_snare_center_vl(11|12|13|14)\.")], dict(sec=.7)),
    ("snarerim", "Live Rimshot Snare", "Snares", "A real snare hit on the rim and head", "acoustic crack live", "hit", [("virt", r"snaremic/snare/snaremic_snare_rimshot_vl(8|9|10)\.", ("snaremic", "oh", .6))], dict(sec=.8)),
    ("snaretight", "Tight 10 Snare", "Snares", "A small, high, tight snare", "acoustic tight high breakbeat", "hit", [("frank", r"10_basic/top/sn_vl5_rr\d", ("top", "oh", .5))], dict(sec=.6)),
    ("snarefat", "Fat 14 Snare", "Snares", "A deep, full 14-inch snare", "acoustic fat rock", "hit", [("frank", r"14a_basic/top/sn_vl9_rr\d", ("top", "oh", .5))], dict(sec=.8)),
    ("snarebig", "Giant 20 Snare", "Snares", "A 20-inch drum with snare wires, very low", "acoustic low big", "hit", [("frank", r"20_basic/top/sn_vl5_rr\d", ("top", "oh", .5))], dict(sec=1)),
    ("claps", "Group Claps", "Claps", "Real people clapping together", "hands crowd live", "hit", [("vcsl", ST + r"Claps/Clap_rr\d")], dict(sec=.7)),
    ("clap", "Solo Hand Clap", "Claps", "One pair of real hands", "hands natural dry", "hit", [("body", r"/handclap_vl2_rr\d")], dict(sec=.5)),
    ("snap", "Real Finger Snap", "Rims & Snaps", "Real finger snaps", "snap natural rnb", "hit", [("body", r"/snap_r_rr\d")], dict(sec=.4)),
    ("cross", "Live Cross-Stick", "Rims & Snaps", "A stick laid across a real snare", "rim sidestick rnb ballad", "hit", [("virt", r"snaremic/snare/snaremic_snare_crossstick_vl(9|10|11|12)\.", ("snaremic", "oh", .6))], dict(sec=.5)),
    ("claves", "Wooden Claves", "Rims & Snaps", "Real claves", "wood latin click", "hit", [("vcsl", ST + "Claves/Claves1_Hit_v(2|3)_rr1")], dict(sec=.5)),
    ("hat", "Live Closed Hat", "Hats", "A real closed hi-hat", "acoustic hihat live", "hit", [("virt", r"oh/hh/oh_hh_closed_vl2_rr\d"), ("virt", r"oh/hh/oh_hh_closed_vl3_rr\d")], dict(sec=.35)),
    ("hatlofi", "Lo-Fi Live Hat", "Hats", "A real hi-hat through an old microphone", "acoustic hihat lofi dusty", "hit", [("virt", r"lofi/hh/lofi_hh_closed_vl3_rr\d")], dict(sec=.35)),
    ("hatpedal", "Live Pedal Hat", "Hats", "A real hi-hat closed with the foot", "acoustic hihat jazz", "hit", [("virt", r"oh/hh/oh_hh_pedal_vl3_rr\d")], dict(sec=.35)),
    ("hathalf", "Live Half-Open Hat", "Open Hats", "A real hi-hat, half open and sizzling", "acoustic hihat rock", "hit", [("virt", r"oh/hh/oh_hh_half_vl3_rr\d")], dict(sec=1.2)),
    ("hatopen", "Live Open Hat", "Open Hats", "A real open hi-hat", "acoustic hihat live", "hit", [("virt", r"oh/hh/oh_hh_open_vl3_rr\d")], dict(sec=1.6)),
    ("crash", "Live Crash", "Cymbals", "A real crash cymbal", "acoustic cymbal", "hit", [("virt", r"oh/crash/oh_crash_crash_vl3_rr(1|2)")], dict(sec=4)),
    ("china", "China Cymbal", "Cymbals", "A real, trashy china cymbal", "acoustic cymbal trash rock", "hit", [("rusty", r"china_18/[^/]*/oh/cn_[a-z]*_?vl3_rr1")], dict(sec=3)),
    ("ride", "Live Ride", "Cymbals", "A real ride cymbal", "acoustic cymbal jazz", "hit", [("virt", r"oh/ride/oh_ride_ride_vl2_rr\d")], dict(sec=2.5)),
    ("ridebell", "Live Ride Bell", "Cymbals", "The bell of a real ride cymbal", "acoustic cymbal bell", "hit", [("virt", r"oh/ride/oh_ride_bell_vl2_rr(1|2)")], dict(sec=2.5)),
    ("swell", "Cymbal Swell", "Cymbals", "A real cymbal rolled up slowly", "riser cymbal cinematic transition", "hit", [("vcsl", ST + "Suspended Cymbal 1/susCymb1_cresc_2s")], dict(sec=5, whole=True)),
    ("tomhigh", "Live High Tom", "Toms", "A real high tom", "acoustic drum fill", "hit", [("virt", r"oh/htom/oh_htom_center_vl(11|12|13)\.")], dict(sec=1.2)),
    ("tomlow", "Live Floor Tom", "Toms", "A real low tom", "acoustic drum fill", "hit", [("virt", r"oh/ltom/oh_ltom_center_vl(11|12|13)\.")], dict(sec=1.6)),
    # --- percussion
    ("shaker", "Hand Shaker", "Percussion", "A real shaker, there and back", "shaker afro latin", "hit", [("vcsl", ST + r"Shaker, Small/Mid_ShakerHighFaster_(Down|Up)_rr\d")], dict(sec=.35)),
    ("tamb", "Real Tambourine", "Percussion", "A real tambourine", "tambourine soul pop", "hit", [("vcsl", ST + r"Tambourine 1/Tamb1_Hit_v\d")], dict(sec=.7)),
    ("cowbell", "Metal Cowbell", "Percussion", "A real cowbell", "cowbell latin rock", "hit", [("vcsl", ST + "Cowbells/Cowbell1_Hit_v(2|3)")], dict(sec=.8)),
    ("tri", "Steel Triangle", "Percussion", "A real triangle", "triangle metal", "hit", [("vcsl", ST + r"Triangles/Triangle3_Hit_v2_rr\d")], dict(sec=2.5)),
    ("cabasa", "Real Cabasa", "Percussion", "A real cabasa", "cabasa latin shaker", "hit", [("vcsl", ST + r"Cabasa/Cabasa1_Hit_rr\d")], dict(sec=.5)),
    ("guiro", "Real Guiro", "Percussion", "A real scraped guiro", "guiro latin reggaeton", "hit", [("vcsl", ST + "Guiro/Guiro_Med")], dict(sec=.8, whole=True)),
    ("sleigh", "Sleigh Bells", "Percussion", "Real sleigh bells", "christmas bells winter", "hit", [("vcsl", ST + r"Sleigh Bells/Sleighbells_Hit_rr\d")], dict(sec=.9)),
    ("wood", "Real Woodblock", "Percussion", "A real woodblock", "wood click latin", "hit", [("vcsl", ST + r"Woodblock/wood_click_f_rr\d")], dict(sec=.4)),
    ("bongohi", "Skin Bongo High", "Percussion", "A real high bongo", "bongo latin hand drum", "hit", [("vcsl", ME + r"Bongos/BongoH_Hit1_v3_rr\d")], dict(sec=.6)),
    ("bongolo", "Skin Bongo Low", "Percussion", "A real low bongo", "bongo latin hand drum", "hit", [("vcsl", ME + r"Bongos/BongoL_Hit1_v3_rr\d")], dict(sec=.7)),
    ("congahi", "Quinto Conga", "Percussion", "A real high conga", "conga latin afro hand drum", "hit", [("vcsl", ME + r"Conga/Quinto_HitN_v3_rr\d")], dict(sec=.8)),
    ("congalo", "Tumba Conga", "Percussion", "A real low conga", "conga latin afro hand drum", "hit", [("vcsl", ME + r"Conga/Tumba_HitN_v3_rr\d")], dict(sec=1)),
    ("darbuka", "Darbuka Doum", "Percussion", "The low stroke of a real darbuka", "arabic hand drum world", "hit", [("wperc", r"Darbuka/doom_01_0\d")], dict(sec=.9)),
    ("frame", "Frame Drum", "Percussion", "A real, large frame drum", "hand drum cinematic world", "hit", [("vcsl", ME + r"Frame Drum/HDrumL_Hit_v3_rr\d")], dict(sec=1.5)),
    ("cajon", "Cajon Bass", "Percussion", "The deep middle of a real cajon", "cajon acoustic kick", "hit", [("vcsl", ST + r"Cajon/Cajon_hit1_f_rr\d")], dict(sec=.7)),
    ("cajonslap", "Cajon Slap", "Percussion", "The bright edge of a real cajon", "cajon acoustic snare", "hit", [("vcsl", ST + r"Cajon/Cajon_hit3_f_rr\d")], dict(sec=.6)),
    ("castanets", "Spanish Castanets", "Percussion", "Real castanets", "castanets flamenco", "hit", [("wperc", r"Castanets/0[1-4]\.")], dict(sec=.4)),
    ("stomp", "Foot Stomp", "Percussion", "A real foot on a floor", "stomp folk body", "hit", [("body", r"/stomp_r_vl2_rr\d")], dict(sec=.6)),
    ("timpani", "Orchestra Timpani", "Percussion", "A real orchestral kettledrum", "orchestral cinematic drum boom", "hit", [("vcsl", ME + r"Timpani 1/Hit/Timpani3_Hit_v4_rr\d")], dict(sec=3)),
    # --- effects
    ("gong", "Real Gong", "FX", "A real, big gong", "gong cinematic asian impact", "hit", [("vcsl", ST + r"Gong 1/gong_f\.")], dict(sec=7)),
    ("chimes", "Wind Chimes", "FX", "Real chimes swept upwards", "mark tree transition dreamy", "hit", [("vcsl", ST + "Mark Trees/Legacy/windchimes_asc1")], dict(sec=5, whole=True)),
    ("vibraslap", "Vibraslap", "FX", "A real vibraslap rattle", "rattle phonk funny", "hit", [("vcsl", ST + r"Vibraslap/Legacy/vibraslap_rr(1|2)")], dict(sec=2)),
    ("flexatone", "Flexatone", "FX", "A real, wobbling flexatone", "cartoon spooky", "hit", [("vcsl", ST + r"Flexatone/flexatone_long\.")], dict(sec=3, whole=True)),
    ("train", "Train Whistle", "FX", "A wooden train whistle", "whistle train", "hit", [("vcsl", "Aerophones/Edge-blown Aerophones/Train Whistle, Toy/Main_TrainLow_Double")], dict(sec=3, whole=True)),
    ("ocean", "Ocean Drum", "FX", "Beads rolling in a real ocean drum, like waves", "waves sea ambient texture", "hit", [("vcsl", "Membranophones/Other Membranophones/Ocean Drum/OceanDrum_Sus_1")], dict(sec=7, whole=True)),
]
# how loud the synthesized sounds of each category are (the middle one, measured with loudness() below): the recorded ones match
LEVEL = {"Kicks": .325, "Snares": .165, "Claps": .138, "Rims & Snaps": .085, "Hats": .045, "Open Hats": .093, "Percussion": .128, "Toms": .164, "Bass": .11, "Plucks": .151,
         "Keys": .107, "Cymbals": .13, "Mallets & Bells": .135, "Strings & Brass": .111, "FX": .133}
PITCH = {"c": 0, "d": 2, "e": 4, "f": 5, "g": 7, "a": 9, "b": 11}


def fetch(url, tries=4):
    for i in range(tries):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "instrument-builder"}), timeout=90) as r:
                return r.read()
        except Exception:
            if i == tries - 1:
                raise
            time.sleep(2 * (i + 1))


def tree(cache, key):
    f = cache / "trees" / (key + ".json")
    if not f.exists():
        owner, repo, ref = REPOS[key].split("/")
        f.parent.mkdir(parents=True, exist_ok=True)
        f.write_bytes(fetch(f"https://api.github.com/repos/{owner}/{repo}/git/trees/{ref}?recursive=1"))
    return [t["path"] for t in json.loads(f.read_text("utf-8"))["tree"] if t["type"] == "blob" and t["path"].lower().endswith((".wav", ".flac"))]


def local(cache, key, path):
    return cache / "audio" / key / re.sub(r'[<>:"|?*]', "_", path)


def download(cache, key, path):
    f = local(cache, key, path)
    if f.exists() and f.stat().st_size > 200:
        return
    owner, repo, ref = REPOS[key].split("/")
    q = urllib.parse.quote(path)
    d = fetch(f"https://raw.githubusercontent.com/{owner}/{repo}/{ref}/{q}")
    if d[:40].startswith(b"version https://git-lfs"):
        d = fetch(f"https://media.githubusercontent.com/media/{owner}/{repo}/{ref}/{q}")
    f.parent.mkdir(parents=True, exist_ok=True)
    f.write_bytes(d)


def note_of(m):
    n = m["n"]
    return (PITCH[n[0].lower()] + (1 if "#" in n else -1 if n[1:] == "b" else 0)) % 12, int(m["o"]) if m["o"] else None


def load(f):
    x, sr = sf.read(f, dtype="float64", always_2d=True)
    if x.shape[1] > 1:  # to mono: the middle, or the louder side when the sides disagree (they would cancel)
        l, r = x[:, 0], x[:, 1]
        c = float(np.dot(l, r) / (np.linalg.norm(l) * np.linalg.norm(r) + 1e-12))
        x = (l + r) / 2 if c > .35 else (l if np.dot(l, l) >= np.dot(r, r) else r)
    else:
        x = x[:, 0]
    if sr != SR:  # band-limited, through the spectrum
        n = len(x)
        pad = np.concatenate([x, np.zeros(4096)])
        X = np.fft.rfft(pad)
        m = int(round(len(pad) * SR / sr))
        Y = np.zeros(m // 2 + 1, complex)
        k = min(len(X), len(Y))
        Y[:k] = X[:k]
        x = np.fft.irfft(Y, m)[: int(n * SR / sr)] * (m / len(pad))
    return x - x.mean()


def trim(x, whole=False):
    peak = np.abs(x).max() + 1e-12
    if whole:
        a = max(0, int(np.argmax(np.abs(x) > peak * .004)) - 200)
    else:  # the start of the sound: the last quiet moment before it first gets loud
        loud = int(np.argmax(np.abs(x) > peak * .25))
        env = np.abs(x[:loud + 1])
        quiet = np.nonzero(env[max(0, loud - int(.09 * SR)):] > peak * .02)[0]
        a = max(0, max(0, loud - int(.09 * SR)) + (int(quiet[0]) if len(quiet) else 0) - 44)
    x = x[a:].copy()
    k = min(len(x), 48)
    x[:k] *= np.linspace(0, 1, k)
    return x


def pitch(x, pc=None):
    """The note's frequency as a MIDI number, by autocorrelation (near pitch class pc when given), and how sure."""
    best = (None, 0.)
    votes = []
    for at in (.12, .25, .45):
        w = x[int(at * SR): int(at * SR) + 8192]
        if len(w) < 4096:
            continue
        w = w * np.hanning(len(w))
        F = np.fft.rfft(w, 32768)
        ac = np.fft.irfft(np.abs(F) ** 2)[:4000]
        env = np.fft.irfft(np.abs(np.fft.rfft(np.hanning(len(w)), 32768)) ** 2)[:4000]
        ac = ac / (env / env[0] + 1e-9) / (ac[0] + 1e-12)
        lo, hi = 10, min(1700, len(w) // 3)  # 26 Hz to 4.4 kHz
        pk = [i for i in range(lo, hi) if ac[i] > ac[i - 1] and ac[i] >= ac[i + 1] and ac[i] > .3]
        if pc is not None:
            pk = [i for i in pk if abs(((69 + 12 * math.log2(SR / i / 440)) - pc + 6) % 12 - 6) < .75]
        if not pk:
            continue
        top = max(ac[i] for i in pk)
        i = next(i for i in pk if ac[i] > top * .9)  # the shortest period that is nearly the best
        a, b, c = ac[i - 1], ac[i], ac[i + 1]
        p = i + .5 * (a - c) / (a - 2 * b + c + 1e-15)
        votes.append((69 + 12 * math.log2(SR / p / 440), float(ac[i])))
    if votes:
        m = statistics.median(v for v, _ in votes)
        best = (m, statistics.mean(c for _, c in votes))
    return best


def fine(x, n):
    """How far (in cents) the fundamental of note n is off, from the spectrum: for bars and bells, whose partials aren't harmonic."""
    w = x[int(.03 * SR): int(.03 * SR) + SR]
    F = np.abs(np.fft.rfft(w * np.hanning(len(w)), 1 << 19))
    c = np.arange(-70, 71)
    i = np.round(440 * 2 ** ((n + c / 100 - 69) / 12) * (1 << 19) / SR).astype(int)
    v = F[np.minimum(i, len(F) - 1)]
    k = int(np.argmax(v))
    return float(c[k]) if 3 < k < 137 and v[k] > F.max() * .05 else 0.


def loop(x, sec=3.4):
    """A held note: its start, then a stretch that repeats, crossfaded into itself."""
    n = len(x)
    rms = np.sqrt(np.convolve(x * x, np.ones(2205) / 2205, "same"))
    steady = np.nonzero(rms > rms.max() * .35)[0]
    end = min(int(steady[-1]) - 4000, int(sec * SR))
    if end < .9 * SR:
        end = min(int(steady[-1]), n) - 500
    fade = int(min(.35 * SR, end * .25))
    a0 = max(int(.35 * SR), int(end * .35)) if end > SR else int(end * .4)
    tail = x[end - fade:end]
    best, at = -2, a0
    for a in range(max(fade, a0), max(fade, a0) + min(4000, max(1, end - 2 * fade - a0)), 1 if end < SR else 2):  # where the loop's start looks most like its end
        h = x[a - 1024:a] if a >= 1024 else x[:a]
        t = tail[-len(h):]
        c = float(np.dot(h, t) / (np.linalg.norm(h) * np.linalg.norm(t) + 1e-12))
        if c > best:
            best, at = c, a
    y = x[:end].copy()
    head = x[at - fade:at]
    k = np.linspace(0, 1, fade)
    if best > .6:
        y[end - fade:] = tail * (1 - k) + head * k  # alike: an even fade keeps the level
    else:
        y[end - fade:] = tail * np.cos(k * np.pi / 2) + head * np.sin(k * np.pi / 2)
    return y, at / SR, end / SR, best


def loudness(x, sec=.4):
    """The loudest 50 ms in the first moments, weighted roughly as ears do."""
    w = x[: int(sec * SR)]
    if len(w) < 2205:
        w = np.concatenate([w, np.zeros(2205 - len(w))])
    X = np.fft.rfft(w)
    f = np.fft.rfftfreq(len(w), 1 / SR) + 1e-9
    a = 12194 ** 2 * f ** 4 / ((f * f + 20.6 ** 2) * np.sqrt((f * f + 107.7 ** 2) * (f * f + 737.9 ** 2)) * (f * f + 12194 ** 2)) * 1.2589
    y = np.fft.irfft(X * np.sqrt(np.maximum(a, .02)), len(w))
    return float(np.sqrt(np.convolve(y * y, np.ones(2205) / 2205, "valid").max()) + 1e-9)


def ogg(x):
    b = io.BytesIO()
    with sf.SoundFile(b, "w", SR, 1, format="OGG", subtype="VORBIS", compression_level=.5) as f:
        for i in range(0, len(x), 8192):
            f.write(x[i:i + 8192].astype(np.float32))
    return b.getvalue()


def pick(cache, inst):
    """The files each layer uses: [[(note class, octave, repository, path, second mic path, share)]]"""
    layers, opt = inst[6], inst[7]
    out = []
    for l in layers:
        key, pat = l[0], re.compile(l[1])
        rows = []
        for p in tree(cache, key):
            m = pat.search(p)
            if not m or "/small/" in p:
                continue
            pc, o = note_of(m) if "n" in (m.groupdict() or {}) else (None, None)
            two = (p.replace(l[2][0], l[2][1]), l[2][2]) if len(l) > 2 else (None, 0)
            rows.append((pc, o, key, p, *two))
        if not rows:
            raise SystemExit(f"{inst[0]}: nothing matches {l[1]}")
        if inst[5] != "hit" and all(r[1] is not None for r in rows):  # only the notes that will be used
            keep = set(thin({r[0] + 12 * r[1] for r in rows}, opt["every"]))
            rows = [r for r in rows if r[0] + 12 * r[1] in keep]
        out.append(rows)
    return out


def thin(notes, every):
    """Notes at least `every` semitones apart, keeping both ends."""
    keep = []
    for n in sorted(notes):
        if not keep or n - keep[-1] >= every:
            keep.append(n)
    top = max(notes)
    if top != keep[-1]:  # (the top note replaces one right below it)
        if len(keep) > 1 and top - keep[-1] < every / 2:
            keep.pop()
        keep.append(top)
    return keep


def make(args):
    cache, inst = args
    iid, name, cat, desc, tags, how, _, opt = inst
    files, zones, report = {}, [], []
    for li, rows in enumerate(pick(cache, inst)):
        top = 9 if li == len(inst[6]) - 1 else .62  # the velocity a layer plays up to (9: any)
        got = []
        for pc, o, key, p, two, share in rows[:4] if how == "hit" else rows:
            x = load(local(cache, key, p))
            if two:
                y = load(local(cache, key, two))
                n = min(len(x), len(y))
                x = x[:n] / (np.abs(x).max() + 1e-9) + share * y[:n] / (np.abs(y).max() + 1e-9)
            got.append([pc, o, p, trim(x, opt.get("whole", False))])
        if how == "hit":
            level = [(60, 0., x, p) for _, _, p, x in got]
            sets = [(top, level)]
        else:
            seen = []
            for pc, o, p, x in got:
                m, sure = pitch(x, pc)
                seen.append((pc, o, p, x, m, sure))
            # how many octaves this collection's names are away from the real pitch: what most notes say
            off = [round((m - (pc + 12 * (o + 1))) / 12) for pc, o, _, _, m, sure in seen if m is not None and o is not None and sure > .6]
            shift = statistics.mode(off) if off else 0
            notes = []
            for pc, o, p, x, m, sure in seen:
                if o is not None:
                    n = pc + 12 * (o + 1 + shift)
                    n = opt.get("named", {}).get(n, n)
                    # (a partial can win over the fundamental: only its cents are used)
                    c = ((m - n + 6) % 12 - 6) * 100 if m is not None and sure > .6 else 0.
                elif m is not None:
                    n = round(m)
                    c = (m - n) * 100
                else:
                    continue
                if iid == "tubular":  # (tuned by its strike note, which none of its partials is)
                    c = 0.
                elif cat == "Mallets & Bells" or n > 96:
                    c = fine(x, n)
                c = opt.get("cents", {}).get(n, c)
                if n not in opt.get("skip", ()):
                    notes.append((n, c if abs(c) < 70 else 0., x, p))
            report.append(f"octaves {dict((v, off.count(v)) for v in set(off))} cents {round(statistics.median(c for _, c, _, _ in notes))} (worst {round(max((c for _, c, _, _ in notes), key=abs))})")
            one = {}
            for z in notes:
                one.setdefault(z[0], z)
            sets = [(top, list(one.values()))]
            sets = [(t, [z for z in s if z[0] in set(thin([q[0] for q in s], opt["every"]))]) for t, s in sets]
        for t, s in sets:
            for n, c, x, p in sorted(s, key=lambda z: z[0]):
                la = lb = 0.
                if how == "hold":
                    x, la, lb, like = loop(x)
                    report.append(f"{like:.2f}")
                else:
                    x = x[: int(opt["sec"] * SR)]
                    env = np.abs(x)
                    quiet = np.nonzero(env > env.max() * .0012)[0]
                    x = x[: int(quiet[-1]) + 400]
                    k = min(int(len(x) * .25), int((.4 if len(x) > SR else .06) * SR))
                    x[-k:] *= np.cos(np.linspace(0, np.pi / 2, k)) ** 2
                x = x * (.1 / loudness(x, 10 if opt.get("whole") else .4))
                pk = np.abs(x).max()
                f = f"{iid}/{len(files):02d}.ogg"
                files[f] = (x, pk)
                zones.append([int(n), round(-c, 1), t, f] + ([round(la, 5), round(lb, 5)] if how == "hold" else []))
    # one gain for the whole instrument: the loudest peak at .97, so notes keep their balance
    peak = max(pk for _, pk in files.values())
    want = LEVEL[cat] / (.097 / peak)
    if how == "hit" and want > 1.15:  # its peaks would keep it quieter than the synthesized drums: rounded off a little, as tape would
        d = min(want, 2.2)
        files = {f: (np.tanh(x / peak * d), 0) for f, (x, _) in files.items()}
        files = {f: (x * (.1 / loudness(x, 10 if opt.get("whole") else .4)), 0) for f, (x, _) in files.items()}
        files = {f: (x, np.abs(x).max()) for f, (x, _) in files.items()}
        peak = max(pk for _, pk in files.values())
    g = .97 / peak
    data = {f: ogg(x * g) for f, (x, _) in files.items()}
    return inst, zones, g * .1, data, report


def main():
    cache = pathlib.Path(sys.argv[1]).resolve()
    only = {a for a in sys.argv[2:] if a != "--download"}
    todo = [i for i in I if not only or i[0] in only]
    assert len({i[0] for i in I}) == len(I)
    catalog = json.loads((ROOT / "data/sounds.json").read_text("utf-8"))
    taken = {s["name"].lower() for s in catalog["sounds"]}
    clash = [i[1] for i in I if i[1].lower() in taken]
    assert not clash and len({i[1] for i in I}) == len(I), clash
    want = set()
    for inst in todo:
        for rows in pick(cache, inst):
            rows = rows[:4] if inst[5] == "hit" else rows
            for _, _, key, p, two, _ in rows:
                want.add((key, p))
                if two:
                    want.add((key, two))
    need = [w for w in want if not local(cache, *w).exists()]
    print(len(todo), "instruments,", len(want), "recordings,", len(need), "to download", flush=True)
    with cf.ThreadPoolExecutor(12) as ex:
        for i, _ in enumerate(ex.map(lambda w: download(cache, *w), need), 1):
            if i % 100 == 0:
                print(" ", i, flush=True)
    if "--download" in sys.argv:
        return
    cats = {c["name"]: c for c in catalog["categories"]}
    sounds, pack = [], {}
    with cf.ProcessPoolExecutor(8) as ex:
        for k, (inst, zones, level, data, report) in enumerate(ex.map(make, [(cache, i) for i in todo])):
            iid, name, cat, desc, tags, how, _, opt = inst
            pack.update(data)
            c = cats[cat]["color"]
            h, l, s = colorsys.rgb_to_hls(*(int(c[j:j + 2], 16) / 255 for j in (1, 3, 5)))
            rgb = colorsys.hls_to_rgb((h + (k * 7 % 11 - 5) * .006) % 1, l, s)
            sounds.append({"id": "real-" + iid, "name": name, "cat": cat, "kind": cats[cat]["kind"], "color": "#" + "".join(f"{round(v * 255):02x}" for v in rgb),
                           "desc": desc, "tags": tags + " real recorded organic", "eng": "real", "p": {"play": how, "rel": opt.get("rel", 0), "z": zones},
                           "root": 60 if how == "hit" else int(cats[cat].get("root", 60)), "ord": 10000 + k, "g": round(min(1, LEVEL[cat] / level), 4)})
            size = sum(map(len, data.values()))
            print(f"{iid:12} {len(zones):3} notes {zones[0][0]:3}..{zones[-1][0]:3} {size / 1e6:5.2f} MB  {' '.join(report)[:150]}", flush=True)
    if only:
        return
    (ROOT / "data/instruments.json").write_text(json.dumps({"generatedBy": "tools/make-instruments.py", "count": len(sounds), "sounds": sounds}, separators=(",", ":")).replace('{"id"', '\n{"id"') + "\n", "utf-8", newline="\n")
    (ROOT / "assets").mkdir(exist_ok=True)
    with zipfile.ZipFile(ROOT / "assets/instruments.zip", "w", zipfile.ZIP_STORED) as z:
        for f, d in sorted(pack.items()):
            z.writestr(zipfile.ZipInfo(f, (2026, 1, 1, 0, 0, 0)), d)
    print(len(sounds), "sounds,", len(pack), "recordings,", round((ROOT / "assets/instruments.zip").stat().st_size / 1e6, 1), "MB")


if __name__ == "__main__":
    main()
