#!/usr/bin/env python3
"""Build data/phonetics/en-us-ipa.tsv from CMUdict (ARPAbet -> General American IPA).

Usage:
    python scripts/build-phonetics.py path/to/cmudict.dict

Source: https://github.com/cmusphinx/cmudict (BSD-style license, see
data/phonetics/CMUDICT-LICENSE). Output: one "word<TAB>ipa[<TAB>ipa2]" line per word, sorted,
at most two pronunciations that differ in vowels or stress (e.g. read: rɛd / rid), lowercase words made of
letters, apostrophes and hyphens.
Stress marks go before the syllable onset (maximal legal English onset); words
with a single vowel get no stress mark.
"""
import re
import sys
from pathlib import Path

VOWELS = {
    "AA": "ɑ", "AE": "æ", "AO": "ɔ", "AW": "aʊ", "AY": "aɪ", "EH": "ɛ", "EY": "eɪ",
    "IH": "ɪ", "IY": "i", "OW": "oʊ", "OY": "ɔɪ", "UH": "ʊ", "UW": "u",
}
CONSONANTS = {
    "B": "b", "CH": "tʃ", "D": "d", "DH": "ð", "F": "f", "G": "ɡ", "HH": "h", "JH": "dʒ",
    "K": "k", "L": "l", "M": "m", "N": "n", "NG": "ŋ", "P": "p", "R": "r", "S": "s",
    "SH": "ʃ", "T": "t", "TH": "θ", "V": "v", "W": "w", "Y": "j", "Z": "z", "ZH": "ʒ",
}
# Legal English onsets (ARPAbet), used to place the stress mark before the syllable.
ONSETS = {tuple(o.split()) for o in """
P B T D K G F V TH DH S Z SH ZH HH CH JH M N L R W Y
P L|P R|P Y|B L|B R|B Y|T R|T W|T Y|D R|D W|D Y|K L|K R|K W|K Y|G L|G R|G W|G Y
F L|F R|F Y|TH R|TH W|SH R|HH Y|HH W|M Y|N Y|V Y|L Y|S P|S T|S K|S M|S N|S L|S W|S F
S P L|S P R|S P Y|S T R|S T Y|S K R|S K W|S K Y|S K L
""".replace("\n", "|").split("|") if o.strip()} | {(c,) for c in CONSONANTS if c != "NG"}

WORD = re.compile(r"^[a-z][a-z'\-]*$")


def vowel_ipa(base: str, stress: str) -> str:
    if base == "AH":
        return "ʌ" if stress in "12" else "ə"
    if base == "ER":
        return "ɝ" if stress in "12" else "ɚ"
    return VOWELS[base]


def to_ipa(phones: list[str]) -> str:
    parsed = []  # (base, stress or None)
    for p in phones:
        m = re.fullmatch(r"([A-Z]+)([012])?", p)
        if not m:
            raise ValueError(p)
        parsed.append((m.group(1), m.group(2)))
    vowel_count = sum(1 for _, s in parsed if s is not None)
    out: list[str] = [""] * len(parsed)
    marks: dict[int, str] = {}
    for i, (base, stress) in enumerate(parsed):
        if stress is None:
            out[i] = CONSONANTS[base]
            continue
        out[i] = vowel_ipa(base, stress)
        if vowel_count > 1 and stress in "12":
            # walk back over consonants, keep the longest legal onset
            j = i
            while j > 0 and parsed[j - 1][1] is None:
                j -= 1
            start = i
            for k in range(j, i):
                if tuple(b for b, _ in parsed[k:i]) in ONSETS:
                    start = k
                    break
            marks[start] = "ˈ" if stress == "1" else "ˌ"
    return "".join(marks.get(i, "") + s for i, s in enumerate(out))


def skeleton(ipa: str) -> str:
    """Vowels and stress marks only."""
    return "".join(ch for ch in ipa if ch in "ˈˌɑæɔaʊɪɛeiouʌəɝɚ")


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    entries: dict[str, list[str]] = {}
    for line in Path(sys.argv[1]).read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        word, *phones = line.split()
        word = word.split("(", 1)[0]  # "read(2)" is a variant of "read"
        if not WORD.match(word):
            continue
        variants = entries.setdefault(word, [])
        ipa = to_ipa(phones)
        # keep a second reading only when vowels or stress differ (read: rɛd / rid),
        # not for casual consonant drops (don't: doʊnt / doʊn)
        if len(variants) < 2 and all(skeleton(ipa) != skeleton(v) for v in variants):
            variants.append(ipa)
    out = Path(__file__).resolve().parent.parent / "data" / "phonetics" / "en-us-ipa.tsv"
    out.parent.mkdir(parents=True, exist_ok=True)
    with out.open("w", encoding="utf-8", newline="\n") as f:
        for word in sorted(entries):
            f.write(word + "\t" + "\t".join(entries[word]) + "\n")
    print(f"wrote {len(entries)} entries to {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
