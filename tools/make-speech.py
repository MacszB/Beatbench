"""Builds assets/speech.zip: how English words are said, for AI vocals (src/vocals/Pronounce.h).

    python tools/make-speech.py <folder>

The folder holds, from github.com/hexgrad/misaki (Apache-2.0): misaki/data/us_gold.json and us_silver.json; and
tokenizer.json from huggingface.co/onnx-community/Kokoro-82M-v1.0-ONNX. In the zip:
  words.txt    word TAB sounds, sorted by the word's bytes
  letters.txt  for words in no list: "left|letter|right" TAB the sounds that letter gets there, sorted too. The longest
               match counts; only what a shorter one gets wrong is listed. (Trained without 4,000 of the words, it said
               69% of those exactly right and got 5% of all sounds wrong.)
  tokens.txt   each sound's number in the voice model
Takes about three minutes. The result is committed, so building the app doesn't need this.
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


def main():
    folder = pathlib.Path(sys.argv[1])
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
    letters = rules(align(plain))
    vocab = read("tokenizer.json")["model"]["vocab"]
    lines = lambda d: "\n".join(f"{a}\t{b}" for a, b in sorted(d.items())) + "\n"
    out = pathlib.Path(__file__).resolve().parent.parent / "assets" / "speech.zip"
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name, text in (("words.txt", lines(words)), ("letters.txt", lines(letters)), ("tokens.txt", lines(vocab))):
            z.writestr(zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0)), text, zipfile.ZIP_DEFLATED, 9)
    print(len(words), "words,", len(letters), "rules,", out.stat().st_size // 1024, "KB")


main()
