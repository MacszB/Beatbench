"""Builds assets/speech.zip: how English words are said, for AI vocals (src/vocals/Pronounce.h).

    python tools/make-speech.py <folder> [keep]

The folder holds, from github.com/hexgrad/misaki (Apache-2.0): misaki/data/us_gold.json and us_silver.json; and
tokenizer.json from huggingface.co/onnx-community/Kokoro-82M-v1.0-ONNX; and cmudict.dict from github.com/cmusphinx/cmudict
(BSD), for some 70,000 names the first two don't have. Ours, over all of them: data/voice. In the zip:
  words.txt    word TAB sounds, sorted by the word's bytes
  names.txt    the brands among them, which sound the same in every language
  other.txt    how other languages are read (data/voice/letters.txt)
  kanji.txt    how Japanese words are read
  letters.txt  for words in no list: "left|letter|right" TAB the sounds that letter gets there, sorted too. The longest
               match counts; only what a shorter one gets wrong is listed. (Trained without 4,000 of the words, it said
               69% of those exactly right and got 5% of all sounds wrong.)
  tokens.txt   each sound's number in the voice model
Takes about three minutes; with "keep", which leaves letters.txt as it is, a few seconds. The result is committed, so building the app doesn't need this.
"""
import collections
import json
import math
import pathlib
import sys
import zipfile

VOWELS = set("əɪiɛæɑʌOIAɔuɜʊYWᵊᵻ")
WINDOWS = [(0, 0), (0, 1), (1, 1), (1, 2), (2, 2), (2, 3), (3, 3), (3, 4), (4, 4), (4, 5), (5, 5)]  # letters before, after
EDGE = "#" * 6
BARE = str.maketrans("", "", "ˈˌ")


def units(sounds):  # a stress mark belongs to the sound after it
    out, mark = [], ""
    for c in sounds:
        if c in "ˈˌ":
            mark = c
        else:
            out.append(mark + c)
            mark = ""
    return out


def align(words, rounds=4):
    """Which sounds belong to which letter: none to three each, by what goes together most often."""
    cost = None
    for _ in range(rounds):
        seen, result = collections.Counter(), {}
        for w, p in words.items():
            u = units(p)
            b = [x.translate(BARE) for x in u]
            n, m, far = len(w), len(u), 1e9
            best = [[far] * (m + 1) for _ in range(n + 1)]
            took = [[0] * (m + 1) for _ in range(n + 1)]
            best[0][0] = 0
            for i, letter in enumerate(w):
                for j in range(max(0, m - (n - i) * 3), min(m, i * 3) + 1):
                    if best[i][j] >= far:
                        continue
                    for k in range(min(3, m - j) + 1):
                        if cost:
                            c = cost.get((letter, "".join(b[j:j + k])), 14)
                        else:
                            c = (1.2, 0, 6, 9)[k] + 1.5 * sum((x in VOWELS) != (letter in "aeiouy") for x in b[j:j + k])
                        if best[i][j] + c < best[i + 1][j + k]:
                            best[i + 1][j + k], took[i + 1][j + k] = best[i][j] + c, k
            if best[n][m] >= far:
                continue
            j, parts = m, []
            for i in range(n, 0, -1):
                k = took[i][j]
                parts.append("".join(u[j - k:j]))
                seen[w[i - 1], "".join(b[j - k:j])] += 1
                j -= k
            result[w] = parts[::-1]
        total = collections.Counter()
        for (letter, _), c in seen.items():
            total[letter] += c
        cost = {q: -math.log(c / total[q[0]]) for q, c in seen.items()}
    return result


def rules(aligned):
    counts = [collections.defaultdict(collections.Counter) for _ in WINDOWS]
    for w, parts in aligned.items():
        x = EDGE + w + EDGE
        for i, p in enumerate(parts, len(EDGE)):
            for k, (l, r) in enumerate(WINDOWS):
                counts[k][x[i - l:i], x[i], x[i + 1:i + 1 + r]][p] += 1
    out = {}
    for k, seen in enumerate(counts):
        for (left, c, right), sounds in seen.items():
            best = min(sounds.items(), key=lambda t: (-t[1], t[0]))[0]
            shorter = next((out[q] for l, r in reversed(WINDOWS[:k]) if (q := (left[len(left) - l:], c, right[:r])) in out), None)
            if shorter != best:
                out[left, c, right] = best
    return {"|".join(q): p for q, p in out.items()}


# the CMU dictionary's sounds as the voice model writes them
CMU = dict(AA="ɑ", AE="æ", AH="ʌ", AO="ɔ", AW="W", AY="I", B="b", CH="ʧ", D="d", DH="ð", EH="ɛ", ER="ɜɹ", EY="A", F="f",
           G="ɡ", HH="h", IH="ɪ", IY="i", JH="ʤ", K="k", L="l", M="m", N="n", NG="ŋ", OW="O", OY="Y", P="p", R="ɹ", S="s",
           SH="ʃ", T="t", TH="θ", UH="ʊ", UW="u", V="v", W="w", Y="j", Z="z", ZH="ʒ")


def from_cmu(sounds):
    out = ""
    for i, p in enumerate(sounds):
        plain, stress = p.rstrip("012"), p[-1] if p[-1] in "012" else ""
        x = {"AH0": "ə", "ER0": "əɹ"}.get(p, CMU[plain])
        after = sounds[i + 1:i + 3] + ["", ""]
        # (a t between vowels, as in "water", but not in "button")
        if plain == "T" and i and (sounds[i - 1][-1] in "012" or sounds[i - 1] == "R") and after[0][-1:] == "0" and after[:2] != ["AH0", "N"]:
            x = "ɾ"
        out += {"1": "ˈ", "2": "ˌ"}.get(stress, "") + x
    return out


def main():
    folder = pathlib.Path(sys.argv[1])
    lines = lambda d: "\n".join(f"{a}\t{b}" for a, b in sorted(d.items(), key=lambda x: x[0].encode())) + "\n"
    read = lambda n: json.loads((folder / n).read_text(encoding="utf-8"))
    words = {}
    for source in ("us_silver.json", "us_gold.json"):  # (gold: checked by hand, so it goes over silver)
        mine = {}
        for w, p in read(source).items():
            p = p["DEFAULT"] if isinstance(p, dict) else p
            if p and w.isascii() and (w == w.lower() or w.lower() not in mine):
                mine[w.lower()] = p
        words.update(mine)
    plain = {w: p for w, p in words.items() if w.isalpha() and len(w) > 1}
    out = pathlib.Path(__file__).resolve().parent.parent / "assets" / "speech.zip"
    if "keep" in sys.argv:
        letters = zipfile.ZipFile(out).read("letters.txt").decode()
    else:
        letters = lines(rules(align(plain)))
    for l in (folder / "cmudict.dict").read_text(encoding="utf-8").splitlines():
        w, *p = l.split("#")[0].split()
        if w.isalpha() and len(w) > 1 and w not in words and not (w[-1] == "s" and w[:-1] in words):
            words[w] = from_cmu(p)
    ours = pathlib.Path(__file__).resolve().parent.parent / "data" / "voice"
    brands, now = {}, ""
    for l in (ours / "names.txt").read_text(encoding="utf-8").splitlines():
        if l.startswith("#"):
            now = l
            continue
        for w, p in (x.strip().split(" ", 1) for x in l.split("|")):
            words[w] = p
            if now == "# --- brands":
                brands[w] = p
    vocab = read("tokenizer.json")["model"]["vocab"]
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name, text in (("words.txt", lines(words)), ("letters.txt", letters), ("tokens.txt", lines(vocab)), ("names.txt", lines(brands)),
                           ("other.txt", (ours / "letters.txt").read_text(encoding="utf-8")), ("kanji.txt", (ours / "kanji.txt").read_text(encoding="utf-8"))):
            z.writestr(zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0)), text, zipfile.ZIP_DEFLATED, 9)
    print(len(words), "words,", letters.count("\n"), "rules,", out.stat().st_size // 1024, "KB")


main()
