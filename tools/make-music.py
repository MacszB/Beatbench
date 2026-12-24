"""Checks data/music/*-styles.txt, *-genres.txt and *-artists.txt (see data/music/README.md) and writes data/music.txt.

    python tools/make-music.py            everything
    python tools/make-music.py rap        only that part's own mistakes (writes nothing)
"""
import collections
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
HERE = ROOT / "data" / "music"
FAMILIES = {"house", "techno", "trance", "drum and bass", "trap", "drill", "phonk", "hip hop", "lofi", "R&B", "reggaeton", "afro", "amapiano",
            "jersey club", "UK garage", "dubstep", "disco", "funk", "rock", "metal", "synthwave", "hyperpop", "pop", "jazz", "bossa nova", "cinematic", "reggae", "country"}
DRUMS = {"kick", "snare", "clap", "hat", "openhat", "rim", "shaker", "cowbell", "tom", "crash", "ride", "tambourine"}
ROLES = DRUMS | {"bass", "chords", "lead"}
SCALES = {"major", "minor", "dorian", "phrygian", "mixolydian", "harmonic minor", "major pentatonic", "minor pentatonic"}
FEELS = {"sevenths", "sparse", "busy", "simple", "follow", "octaves", "walking", "glide", "offbeat", "pulse", "broken"}
MIX = {"reverb", "delay", "drive", "width", "tone"}
TWEAKS = {"dark", "bright", "sad", "happy", "hard", "soft", "lofi", "clean", "distorted", "wet", "dry", "sparse", "busy", "sampled", "slow", "fast"}
KEYS = ("name", "family", "bpm", "swing", "scale", "groove", "sounds", "chords", "feel", "mix", "why")

SOUNDS = set()
for f in ("sounds.json", "instruments.json"):
    d = json.loads((ROOT / "data" / f).read_text(encoding="utf-8"))["sounds"]
    SOUNDS |= {x["id"] for x in d} if isinstance(d, list) else set(d)

only = sys.argv[1] if len(sys.argv) > 1 else None
wrong = []


def bad(where, what):
    if only is None or where.startswith(only + "-"):
        wrong.append(f"{where}: {what}")


def bpm_ok(t):
    m = re.fullmatch(r"(\d{2,3})(?:-(\d{2,3}))?", t)
    return bool(m) and 40 <= int(m[1]) <= int(m[2] or m[1]) <= 300


def key(name):
    return re.sub(r"[^\w$&+!]+", " ", name.lower().replace("'", "").replace("\u2019", "").replace(".", "")).strip()


def read(kind):
    for f in sorted(HERE.glob(f"*-{kind}.txt")):
        for n, line in enumerate(f.read_text(encoding="utf-8").splitlines(), 1):
            if line.strip() and not line.startswith("#"):
                yield f"{f.name}:{n}", line.strip()


styles, cur = collections.OrderedDict(), None
for at, line in read("styles"):
    if m := re.fullmatch(r"\[([a-z0-9 &'-]+)\]", line):
        cur = m[1]
        if cur in styles:
            bad(at, f"style {cur} is there twice")
        styles[cur] = {"at": at, "groove": []}
        continue
    k, _, v = line.partition(":")
    v = v.strip()
    if cur is None or k not in KEYS:
        bad(at, f"not a key: {k}")
    elif k == "groove":
        parts = [p.split() for p in v.split("|")]
        for p in parts:
            if len(p) != 2 or p[0] not in ROLES:
                bad(at, f"a part is a role and its steps: {' '.join(p)}")
            elif re.fullmatch(r"x-{16}", p[1]):
                p[1] = p[1][:16]
            elif len(p[1]) not in (16, 32) or not re.fullmatch(r"[xo1-9-]+", p[1]):
                bad(at, f"{p[0]} has {len(p[1])} steps (16 or 32 of x o 1-9 -): {p[1]}")
        if len({p[0] for p in parts}) != len(parts):
            bad(at, "a role twice in one groove")
        if "bass" not in {p[0] for p in parts}:
            bad(at, "a groove without a bass rhythm")
        styles[cur]["groove"].append(" | ".join(" ".join(p) for p in parts))
    else:
        styles[cur][k] = v
for i, s in styles.items():
    at = s["at"]
    for k in KEYS:
        if not s.get(k) and k not in ("feel", "mix"):
            bad(at, f"[{i}] has no {k}")
    if s.get("family") not in FAMILIES:
        bad(at, f"[{i}] family {s.get('family')} isn't one")
    if not bpm_ok(s.get("bpm", "")):
        bad(at, f"[{i}] bpm {s.get('bpm')}")
    if s.get("scale") not in SCALES:
        bad(at, f"[{i}] scale {s.get('scale')}")
    try:
        if not 0 <= float(s.get("swing", "0")) <= .66:
            bad(at, f"[{i}] swing {s['swing']}")
    except ValueError:
        bad(at, f"[{i}] swing {s['swing']}")
    if not 2 <= len(s["groove"]) <= 4 and only is None or len(s["groove"]) < 2:
        bad(at, f"[{i}] has {len(s['groove'])} grooves (2 to 4)")
    if len(set(s["groove"])) != len(s["groove"]):
        bad(at, f"[{i}] has the same groove twice")
    has = set()
    for e in s.get("sounds", "").split("|"):
        role, _, ids = e.strip().partition(" ")
        has.add(role)
        if role not in ROLES:
            bad(at, f"[{i}] sounds for {role}?")
        for x in ids.split(","):
            if x.strip() not in SOUNDS:
                bad(at, f"[{i}] no sound {x.strip()!r}")
    used = {p.split()[0] for g in s["groove"] for p in g.split("|") if p.split()}
    for r in sorted((used | {"bass", "chords", "lead"}) - has):
        bad(at, f"[{i}] no sounds for {r}")
    if not re.fullmatch(r"\d( \d)*(; ?\d( \d)*)*", s.get("chords", "")) or re.search(r"[789]", s.get("chords", "")):
        bad(at, f"[{i}] chords {s.get('chords')} (degrees 0 to 6)")
    for w in s.get("feel", "").split():
        if w not in FEELS:
            bad(at, f"[{i}] feel {w}")
    for e in filter(None, (e.strip() for e in s.get("mix", "").split("|"))):
        w = e.split()
        if w[0] not in ROLES or len(w) % 2 == 0 or any(x not in MIX for x in w[1::2]) or any(not re.fullmatch(r"0|1|0?\.\d+", x) for x in w[2::2]):
            bad(at, f"[{i}] mix {e}")
common = {}
for line in (HERE / "common.txt").read_text(encoding="utf-8").splitlines():
    if not line.startswith("#"):
        k, _, v = line.partition(":")
        common[k] = {key(x) for x in v.split(",")}


def is_common(kind, name):
    return "(" in name or key(name) in common[kind]


def plain(name):  # "Filter (band)" is Filter
    return re.sub(r"\s*\((?:band|artist|rapper|producer|singer|dj|group|musician|duo)\)", "", name, flags=re.I)


drums = collections.defaultdict(list)
for i, s in styles.items():
    drums[tuple(sorted(" ".join(sorted(p.strip() for p in g.split("|") if p.split() and p.split()[0] in DRUMS)) for g in s["groove"]))].append(i)
for same in drums.values():
    if len(same) > 1:
        bad(styles[same[-1]]["at"], f"{', '.join(same)} have exactly the same drums")


def tweaks_ok(at, t):
    for w in re.findall(r"scale:(?:harmonic minor|major pentatonic|minor pentatonic|\S+)|\S+", t):
        k, colon, v = w.partition(":")
        if not (w in TWEAKS or (k == "scale" and v in SCALES) or (colon and k in ROLES and v in SOUNDS)):
            bad(at, f"tweak {w}")


genres, names = [], {}
for at, line in read("genres"):
    p = [x.strip() for x in line.split(";")]
    if len(p) != 6:
        bad(at, f"{len(p)} fields, not 6: {line[:60]}")
        continue
    if p[2] not in styles:
        bad(at, f"no style {p[2]}")
    if p[3] and not bpm_ok(p[3]):
        bad(at, f"bpm {p[3]}")
    tweaks_ok(at, p[4])
    if not p[5]:
        bad(at, "what is it?")
    if key(p[0]) in names:
        if at.split("-")[0] == names[key(p[0])].split("-")[0]:
            bad(at, f"{p[0]} is there already ({names[key(p[0])]})")
        continue
    names[key(p[0])] = at
    genres.append(p)
artists, known = [], {}
for at, line in read("artists"):
    p = [x.strip() for x in line.split(";")]
    if len(p) != 5:
        bad(at, f"{len(p)} fields, not 5: {line[:60]}")
        continue
    if p[2] not in styles and key(p[2]) not in names and only is None:
        bad(at, f"no style or genre {p[2]}")
    if p[3] and not bpm_ok(p[3]):
        bad(at, f"bpm {p[3]}")
    tweaks_ok(at, p[4])
    if key(p[0]) in known:
        if at.split("-")[0] == known[key(p[0])].split("-")[0]:
            bad(at, f"{p[0]} is there already ({known[key(p[0])]})")
        continue
    known[key(p[0])] = at
    artists.append(p)
if only:
    n = {k: sum(1 for a, _ in read(k) if a.startswith(only + "-")) for k in ("genres", "artists")}
    own = {i for i, s in styles.items() if s["at"].startswith(only + "-")}
    for at, line in read("artists"):
        p = [x.strip() for x in line.split(";")]
        if at.startswith(only + "-") and len(p) == 5 and p[2] not in styles and key(p[2]) not in names:
            wrong.append(f"{at}: no style or genre {p[2]}")
    print(f"{only}: {len(own)} styles, {n['genres']} genres, {n['artists']} artists")
print("\n".join(wrong[:60]))
print(f"{len(wrong)} mistakes")
if wrong:
    sys.exit(1)
if not only:
    out = ["W\t" + ",".join(sorted(common["genres"]))]
    for i, s in styles.items():
        out.append("S\t" + "\t".join([i, s["name"], s["family"], s["bpm"], s["swing"], s["scale"], " ; ".join(s["groove"]), s["sounds"], s["chords"], s.get("feel", ""), s.get("mix", ""), s["why"]]))
    names = {key(p[0]) for p in genres + artists}
    own_names = {key(p[0]) for p in artists}
    for tag, kind, rows in (("G", "genres", genres), ("A", "artists", artists)):
        for p in rows:
            # its other names: the ordinary words among them count as such on their own
            others = [x.strip() for x in p[1].split(",") if x.strip()]
            # "ambient type beat" is the ambient there is, or a word of its own ("a sad type beat"): not a name for this one
            others = [re.sub(r" type beats?$", "", x, flags=re.I) if x.lower() not in p[0].lower() else x for x in others]
            others = [x for x, y in zip(others, p[1].split(",")) if x == y.strip() or (" " in x and key(x) not in names)]
            if tag == "A":
                others = [x for x in others if key(x) == key(p[0]) or key(x) not in own_names]
            weak = [plain(x) for x in others if is_common(kind, x)]
            others = [plain(x) for x in others if not is_common(kind, x)]
            out.append(tag + "\t" + "\t".join([plain(p[0]), ",".join(others)] + p[2:] + ["common" if is_common(kind, p[0]) else "", ",".join(weak)]))
    (ROOT / "data" / "music.txt").write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")
    print(f"data/music.txt: {len(styles)} styles, {len(genres)} genres, {len(artists)} artists")
