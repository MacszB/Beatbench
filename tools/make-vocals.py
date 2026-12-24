"""Builds the vocal library: data/vocals.json and assets/vocals.zip.

    pip install numpy soundfile onnxruntime pyworld "setuptools<81"
    python tools/make-vocals.py <model folder>

The words are spoken by Kokoro-82M, an open voice model (Apache-2.0), so nobody's recording is in here. The chops are
the same voices moved onto one note with the WORLD vocoder, so they play in tune. The model folder holds, from
huggingface.co/onnx-community/Kokoro-82M-v1.0-ONNX: onnx/model.onnx as kokoro.onnx, tokenizer.json, voices/*.bin; and
us_gold.json from github.com/hexgrad/misaki (how words are pronounced). The results are committed, so building the app
doesn't need this.
"""
import colorsys
import concurrent.futures as cf
import io
import json
import math
import pathlib
import re
import sys
import zipfile

import numpy as np
import onnxruntime as ort
import pyworld
import soundfile as sf

ROOT = pathlib.Path(__file__).resolve().parent.parent
SR, OUT = 24000, 44100
VOICES = {  # short name: (model voice, how it's described, tags)
    "heart": ("af_heart", "a warm woman's voice", "female warm"), "bella": ("af_bella", "a bright woman's voice", "female bright"), "nicole": ("af_nicole", "a whispering woman's voice", "female whisper soft asmr"),
    "aoede": ("af_aoede", "a light woman's voice", "female light"), "kore": ("af_kore", "a clear woman's voice", "female clear"), "sarah": ("af_sarah", "a calm woman's voice", "female calm"), "nova": ("af_nova", "a cool woman's voice", "female cool"),
    "emma": ("bf_emma", "a British woman's voice", "female british"), "isabella": ("bf_isabella", "a soft British woman's voice", "female british soft"),
    "michael": ("am_michael", "a man's voice", "male"), "fenrir": ("am_fenrir", "a strong man's voice", "male strong"), "puck": ("am_puck", "a lively man's voice", "male lively"), "onyx": ("am_onyx", "a deep man's voice", "male deep"),
    "echo": ("am_echo", "a cool man's voice", "male cool"), "george": ("bm_george", "a British man's voice", "male british"), "fable": ("bm_fable", "a British storyteller's voice", "male british"),
}
F, M = ["heart", "bella", "nicole", "aoede", "kore", "sarah", "nova", "emma", "isabella"], ["michael", "fenrir", "puck", "onyx", "echo", "george", "fable"]

# spoken: (mood tags, words); a voice after "@", else they take turns ("=": its turn, but this voice says it more clearly)
WORDS = [
    ("robot techno electronic glitch digital", "System@bella, Control@nova, System control@nova, Signal, Digital, Machine, Reset, Static=kore, Future, Energy, Overload, Access, Connected, Power, Frequency, Gravity, Error=heart, Loading, Activate, Computer, Electric, Transmission, Welcome, Zero, Infinity=isabella"),
    ("dreamy emotional soft lofi rnb", "Angel, Tonight, Forever, Memory, Dreaming, Falling, Paradise, Midnight, Heaven, Shadow, Golden, Summer, Honey, Higher, Closer, Lonely, Butterfly, Ocean, Moonlight, Crystal, Diamond, Remember, Breathe, Imagine, Beautiful, Silence, Velvet, Sunrise, Yesterday, Magic"),
    ("hype club trap drill house", "Go, Hey, Yeah, Let's go, Okay, What, Wait, Drop, Bounce, Louder, Again, Ready, Stop, Listen, Run it, Turn it up, One more time, One two three four, Move, Jump, Dance, Work, Fire, Money, Boss=fenrir, Run, Play, Rewind, Faster=puck, Get up"),
    ("dark phonk trap cinematic", "Danger, Ghost, Devil, Silent, Blood, Murder, Nightmare=onyx, Monster, Poison, Enemy, Darkness, Venom, Warning, Destroy, Mystery"),
    ("phrase hook house pop techno", "Lose control@nova, Let it go, Don't stop, Feel it, Stay with me, Into the night, I can't sleep, Close your eyes, Take me higher, Do you hear me, Never look back, This is the end, Come with me, We are one, Can you feel it, Where are you, All night long, Follow me, Wake up, Set me free"),
]
# sung on one note: (word, voices); how long the vowel is held comes from its length
SUNG = [("Ah", "heart bella michael"), ("Oh", "bella kore onyx"), ("Ooh", "heart aoede"), ("Eh", "nova"), ("Hey", "bella puck"), ("Yeah", "sarah fenrir"), ("La", "aoede"), ("Na", "kore"), ("Love", "heart"), ("You", "bella"), ("Stay", "sarah"),
        ("Tonight", "nova"), ("Higher", "bella"), ("Forever", "heart"), ("Baby", "aoede"), ("Feel", "kore"), ("Falling", "heart"), ("Alone", "sarah"), ("Gone", "michael"), ("Angel", "aoede"), ("Heaven", "bella"), ("Fire", "fenrir"), ("Home", "echo"),
        ("Away", "emma"), ("Dream", "nova"), ("Sky", "isabella"), ("Control", "nova"), ("System", "nova")]
SAY = {"Ah": "ˈɑː", "Oh": "ˈO", "Ooh": "ˈuː", "Eh": "ˈA", "La": "lˈɑː", "Na": "nˈɑː"}
MORE = {"louder": "lˈWdəɹ", "eyes": "ˈIz", "the": "ðə", "a": "ɐ"}  # (the model's own sounds: O as in oh, A as in day)

CATS = [{"name": "Vocal Words", "color": "#ef8fc0", "kind": "drum", "noun": "Vocal"}, {"name": "Vocal Chops", "color": "#d79af0", "kind": "synth", "noun": "Vocal"}]


class Voice:
    def __init__(self, folder):
        self.folder = folder
        self.net = ort.InferenceSession(str(folder / "kokoro.onnx"))
        self.vocab = json.loads((folder / "tokenizer.json").read_text(encoding="utf-8"))["model"]["vocab"]
        self.words = json.loads((folder / "us_gold.json").read_text(encoding="utf-8"))

    def sounds(self, text):
        out = []
        for w in text.replace(",", "").split():
            p = SAY.get(text) or MORE.get(w.lower()) or self.words.get(w.lower()) or self.words.get(w) or self.words.get(w.capitalize())
            if isinstance(p, dict):
                p = p["DEFAULT"]
            if p is None:
                raise SystemExit("no pronunciation for " + w)
            out.append(p)
        return " ".join(out)

    def say(self, text, voice, speed):
        ids = [self.vocab[c] for c in self.sounds(text) + "." if c in self.vocab]
        style = np.fromfile(self.folder / (VOICES[voice][0] + ".bin"), dtype=np.float32).reshape(-1, 1, 256)[len(ids)]
        names = [i.name for i in self.net.get_inputs()]
        return self.net.run(None, dict(zip(names, [np.array([[0, *ids, 0]], np.int64), style, np.array([speed], np.float32)])))[0].reshape(-1).astype(np.float64)


def trim(x):
    n = SR // 200
    e = np.sqrt(np.convolve(x * x, np.ones(n) / n, "same"))
    on = np.where(e > e.max() * .02)[0]
    x = x[max(0, on[0] - SR // 100):on[-1] + SR // 25].copy()
    a, b = SR // 500, SR // 40
    x[:a] *= np.linspace(0, 1, a)
    x[-b:] *= np.linspace(1, 0, b) ** 2
    return x


def sing(x, note, seconds):
    """The voice on one note: a short glide in, the vowel held, vibrato at the end."""
    f0, t = pyworld.harvest(x, SR, f0_floor=60, f0_ceil=600, frame_period=5)
    sp, ap = pyworld.cheaptrick(x, f0, t, SR), pyworld.d4c(x, f0, t, SR)
    voiced = f0 > 0
    level = np.array([np.sqrt(np.mean(x[int(i * SR * .005):int(i * SR * .005) + 240] ** 2) + 1e-12) for i in range(len(f0))])
    # the steadiest loud stretch of the last vowel is what gets longer
    loud = np.where(voiced & (level > level.max() * .45))[0]
    runs = np.split(loud, np.where(np.diff(loud) > 3)[0] + 1)
    run = max((r for r in runs if len(r) >= 8), key=lambda r: (len(r) + r[0] * .3), default=loud)
    a, b = run[len(run) // 4], run[max(len(run) * 3 // 4, len(run) // 4 + 1)]
    more = max(0, int(seconds / .005) - len(f0))
    walk = np.concatenate([np.arange(a), np.linspace(a, b, (b - a) + more), np.arange(b, len(f0))])
    lo = np.floor(walk).astype(int)
    hi, w = np.minimum(lo + 1, len(f0) - 1), (walk - lo)[:, None]
    sp = np.ascontiguousarray(np.exp(np.log(sp[lo]) * (1 - w) + np.log(sp[hi]) * w))
    ap = np.ascontiguousarray(ap[lo] * (1 - w) + ap[hi] * w)
    n, target = len(walk), 440 * 2 ** ((note - 69) / 12)
    s = np.arange(n) * .005
    cents = -70 * np.exp(-s / .035) + 22 * np.clip((s - .3) / .4, 0, 1) * np.sin(2 * np.pi * 5.3 * s)
    f = np.where(voiced[lo], target * 2 ** (cents / 1200), 0.)
    return pyworld.synthesize(f, sp, ap, SR, 5.0)


def ogg(x):
    # a little bite on top (the model is dull up there), one level for all
    import numpy.fft as fft
    X = fft.rfft(x)
    hz = fft.rfftfreq(len(x), 1 / SR)
    X *= (hz / 90) ** 2 / (1 + (hz / 90) ** 2) * 10 ** (4 * (1 / (1 + (4500 / np.maximum(hz, 1)) ** 2)) / 20)
    x = fft.irfft(X, len(x))
    n = min(len(x), SR // 4)
    loud = math.sqrt(max(np.convolve(x * x, np.ones(n) / n, "valid").max(), 1e-9))
    x = np.tanh(x * .2 / loud * 1.1) / 1.1
    x *= min(1, .89 / np.abs(x).max())
    n = round(len(x) * OUT / SR)  # (at the rate of the other sounds)
    x = fft.irfft(fft.rfft(x), n) * n / len(x)
    f = io.BytesIO()
    sf.write(f, x.astype(np.float32), OUT, format="OGG", subtype="VORBIS", compression_level=.35)
    return f.getvalue()


def main():
    v = Voice(pathlib.Path(sys.argv[1]))
    sounds, files, turn = [], {}, 0
    pool = cf.ThreadPoolExecutor(8)

    def add(kind, text, voice, tags, x, note, play, hue):
        _, who, vt = VOICES[voice]
        base = ("word-" if kind == "Vocal Words" else "sung-") + re.sub(r"[^a-z0-9]+", "", text.lower())
        base += "" if not any(s["id"] == "vox-" + base for s in sounds) else "-" + voice
        files[base + ".ogg"] = ogg(x)
        c = colorsys.hls_to_rgb(hue / 360, .73, .7)
        sounds.append({"id": "vox-" + base, "name": text + (" (sung)" if kind == "Vocal Chops" else "") + ("" if base.count("-") == 1 else ", " + voice), "cat": kind, "kind": "drum" if play == "hit" else "synth",
                       "color": "#%02x%02x%02x" % tuple(round(255 * k) for k in c), "desc": f"\"{text}\", " + ("sung by " if kind == "Vocal Chops" else "said by ") + who,
                       "tags": f"vocal voice word chop {'sung singing' if kind == 'Vocal Chops' else 'spoken'} {vt} {tags}", "eng": "real",
                       "p": {"play": play, "rel": 0 if play == "hit" else .08, "z": [[note, 0, 9, "vocals/" + base + ".ogg"]]}})

    jobs = []
    for tags, words in WORDS:
        for w in words.split(", "):
            w, _, clearer = w.partition("=")
            text, _, voice = w.partition("@")
            if not voice:
                voice = (F + M)[turn * 7 % 16]
                voice = clearer or voice
                turn += 1
            jobs.append(("Vocal Words", text, voice, tags, pool.submit(lambda t=text, o=voice: trim(v.say(t, o, .92))), 60, "hit", 330))
    for text, voices in SUNG:
        for voice in voices.split():
            note = 60 if voice in F else 48
            sung = pool.submit(lambda t=text, o=voice, n=note: trim(sing(trim(v.say(t, o, .75)), n, 1.1 if len(t) < 6 else 1.3)))
            jobs.append(("Vocal Chops", text, voice, "melodic pitched pop rnb house trap future", sung, note, "pluck", 290))
    for kind, text, voice, tags, sound, note, play, hue in jobs:
        add(kind, text, voice, tags, sound.result(), note, play, hue)
    (ROOT / "data" / "vocals.json").write_text(json.dumps({"generatedBy": "tools/make-vocals.py", "count": len(sounds), "categories": CATS, "sounds": sounds}, ensure_ascii=False, indent=1) + "\n", encoding="utf-8", newline="\n")
    with zipfile.ZipFile(ROOT / "assets" / "vocals.zip", "w", zipfile.ZIP_STORED) as z:
        for name in sorted(files):
            z.writestr(zipfile.ZipInfo("vocals/" + name, (2026, 1, 1, 0, 0, 0)), files[name])
    print(len(sounds), "sounds,", sum(map(len, files.values())) // 1024, "KB")


main()
